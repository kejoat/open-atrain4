#pragma once
// Mod hook dispatch in the simulation (design docs/design/mod-api.md sections 5 and 6.6, roadmap M8.8). No Lua here:
// the scripting module implements ModHooks for sandboxed Lua states (oa4/scripting/lua_hooks.hpp); tests implement
// it in C++.
//
// - Hook ids are stable dotted names (hook_catalogue()); a ModHooks object keeps a subscriber bitset, so a call point
//   without subscribers costs one bit test and builds no payload.
// - Filters compute a value the simulation then uses. The vanilla computation always runs first (RNG order), the
//   filter gets its result and returns the value to use. Filters are pure: they see the state read-only and get no
//   effect sink; a result outside the hook's declared range is refused (the vanilla value stays), and with
//   set_verify_filters() every filter runs twice and must return the same value.
// - Events are queued where they happen (in order of occurrence) and dispatched at the flush point, tick step 16b,
//   before check_game_end (and once more after it for game.won / game.lost). Handlers change the game only through
//   effect records; each handler's effects are validated and applied as one transaction (apply_effects()).
//
// Call points need the hooks in RuleOptions::hooks (Simulation::set_hooks; the transport and city rules read them
// through Network::rules, which Simulation::attach keeps in step).

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "oa4/sim/game_state.hpp"
#include "oa4/sim/rules.hpp"
#include "oa4/sim/world.hpp"

namespace oa4::sim {

namespace transport {
struct Network;
}
namespace city {
struct City;
}

enum class HookKind : std::uint8_t { filter, event };

// Order = bit index in the subscriber mask; append only (ids are not saved, but keep the list stable for logs).
enum class HookId : std::uint8_t {
    // time (main-loop.md "Hourly", "Daily"; economy.md 7)
    time_hour,
    time_day,
    time_week,
    time_month,
    time_fiscal_year,
    time_season,
    // economy (economy.md 4, 7-9)
    economy_tax_due,
    economy_tax_pay,
    economy_tax_paid,
    economy_bank_open,
    economy_bank_rate,
    economy_bank_limit,
    economy_loan_taken,
    economy_loan_repaid,
    economy_loan_reminder,
    economy_deposit_interest,
    economy_dividend_rate,
    economy_interest_paid,
    economy_dividends_paid,
    economy_annual_report,
    economy_milestone,
    economy_monthly_result,
    // game end (economy.md 11)
    game_end_check,
    game_won,
    game_lost,
    // vehicles (transport.md 4.4-4.7, 6.1)
    vehicle_revenue,
    vehicle_running_cost,
    vehicle_arrived,
    vehicle_departed,
    vehicle_blocked,
    vehicle_bought,
    vehicle_sold,
    // construction (transport.md 3.8, 6.2)
    construction_built,
    construction_removed,
    // city, market, news (city-and-market.md 1.3, 4, 6)
    city_grew,
    market_prices,
    market_weekly,
    market_broker_event,
    news_fire,
    news_fired,
    // events published by mods ("<mod_id>.<name>", oa4.events.emit)
    mod_event,
    // construction prices of the tools (transport.md 3.8.2-3.8.5; M8.9)
    construction_price,
};
inline constexpr std::size_t kHookCount = static_cast<std::size_t>(HookId::construction_price) + 1;
static_assert(kHookCount <= 64, "the subscriber mask is one 64-bit word");

inline constexpr std::size_t kHookArgs = 4;   // payload integers of an event, context integers of a filter
inline constexpr unsigned kMaxEmitDepth = 8;  // mod-to-mod events emitted inside one flush (design section 5)
// Limits against a mod flooding the game (security review M8.13; the instruction budget is per handler call, so
// without them a handler that emits many events at every depth would run k^8 handler calls in one flush):
inline constexpr std::size_t kMaxEffectsPerCall = 256;  // effects of one handler call (one transaction)
inline constexpr std::size_t kMaxEmitsPerCall = 16;     // of them emits
inline constexpr std::size_t kMaxMessagesPerCall = 4;   // of them message boxes
inline constexpr std::size_t kMaxFlushEvents = 4096;    // events one flush dispatches; later emits are dropped
inline constexpr std::size_t kMaxPendingMessages = 32;  // message boxes waiting for the UI; more are dropped
// Reason (Event::b of EventKind::game_lost, arg "reason" of game.lost) when the game.end_check filter ended the game;
// the vanilla reasons are 0 cash, 1 year overflow, 2 takeover.
inline constexpr std::int32_t kLostByMod = 3;

struct HookInfo {
    HookId id;
    std::string_view name;  // stable dotted name, e.g. "economy.bank.rate"
    HookKind kind;
    std::string_view spec;                         // where the call point is specified
    std::array<std::string_view, kHookArgs> args;  // names of the payload / context integers ("" = unused)
    std::int64_t min = 0;                          // filters: allowed result range
    std::int64_t max = 0;
};

// Every hook in HookId order.
[[nodiscard]] std::span<const HookInfo> hook_catalogue() noexcept;
[[nodiscard]] const HookInfo& hook_info(HookId id) noexcept;
[[nodiscard]] const HookInfo* find_hook(std::string_view name) noexcept;
[[nodiscard]] std::string_view to_string(HookId id) noexcept;

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct HookEvent {
    HookId id = HookId::time_hour;
    std::array<std::int64_t, kHookArgs> args{};
    std::string name{};  // mod_event: "<mod_id>.<name>"
    unsigned depth = 0;  // mod_event: emit nesting inside the current flush
};

// Effect records (design 6.3): the only way an event handler changes the game.
enum class EffectKind : std::uint8_t {
    book,               // args: category 0..2, 0 income / 1 expense, amount 0..999,999,999 (economy::book_*)
    set_economy_index,  // args: value, clamped to the rule range economy.index.min..max
    set_bank_closed,    // args: 0 / 1 (the news-event flag)
    emit,               // name "<mod_id>.<name>", args: payload; dispatched in the same flush (depth limit)
    message,            // name: the mod's text key, args: up to 4 integers for %1..%4; queued for the UI
    news_fire,          // args: news id 1..149 (city::news_event with its variant draw); needs the city
    growth_budget,      // args: growth site 0..99 (60.. bus stops), amount -30,000..30,000; needs the network
};

struct Effect {
    EffectKind kind = EffectKind::book;
    std::array<std::int64_t, kHookArgs> args{};
    std::string name{};
};
// A message box a mod asked for (EffectKind::message), waiting for the UI (ModHooks::take_messages()).
struct ModMessage {
    std::string mod{};
    std::string key{};  // the mod's text key
    std::array<std::int64_t, kHookArgs> args{};
};

// The models effects may act on besides GameState (Simulation passes its attached ones). Effects that need a missing
// model are refused; messages without an outbox are dropped (logged at DEBUG).
struct EffectTargets {
    transport::Network* net = nullptr;
    city::City* city = nullptr;
    std::vector<ModMessage>* messages = nullptr;
};
// NOLINTEND(readability-redundant-member-init)

// Receives the effects of one handler call (one transaction).
class EffectSink {
public:
    EffectSink() = default;
    EffectSink(const EffectSink&) = delete;
    EffectSink& operator=(const EffectSink&) = delete;
    EffectSink(EffectSink&&) = delete;
    EffectSink& operator=(EffectSink&&) = delete;
    virtual ~EffectSink() = default;
    // Validates all effects of `mod`'s handler, then applies all of them, or none: false and `error` set when one is
    // invalid.
    virtual bool commit(std::string_view mod, std::span<const Effect> effects, std::string& error) = 0;
};

class ModHooks {
public:
    ModHooks() = default;
    ModHooks(const ModHooks&) = delete;
    ModHooks& operator=(const ModHooks&) = delete;
    ModHooks(ModHooks&&) = delete;
    ModHooks& operator=(ModHooks&&) = delete;
    virtual ~ModHooks() = default;

    [[nodiscard]] bool subscribed(HookId id) const noexcept { return ((mask_ >> static_cast<unsigned>(id)) & 1U) != 0; }
    [[nodiscard]] std::uint64_t mask() const noexcept { return mask_; }

    // Runs the subscribed filters in load order, each on the previous result; `value` is the vanilla result.
    // Must not change the game and must not throw (mod errors are handled and logged inside).
    [[nodiscard]] virtual std::int64_t run_filter(HookId id, std::int64_t value, std::span<const std::int64_t> args,
                                                  const GameState& state) = 0;
    // Runs the handlers of `event` in load order; each handler's effects go to `sink.commit` as one transaction
    // (the state seen by the next handler includes them). Must not throw.
    virtual void run_event(const HookEvent& event, const GameState& state, EffectSink& sink) = 0;

    // Filter purity check: every filter call runs twice; a different second result is refused (vanilla value).
    void set_verify_filters(bool on) noexcept { verify_filters_ = on; }
    [[nodiscard]] bool verify_filters() const noexcept { return verify_filters_; }

    // --- event queue (filled by the call points, emptied at the flush point) ---
    void queue(HookEvent event);
    [[nodiscard]] bool pending() const noexcept { return !queue_.empty(); }
    [[nodiscard]] std::vector<HookEvent> take_queue() noexcept;
    // The events waiting for the next flush. Between ticks only events of execute_now() commands wait; a save keeps
    // them (sidecar "pending_events", M8.10) and a load queues them again, so the next tick dispatches them as before.
    [[nodiscard]] const std::vector<HookEvent>& queued() const noexcept { return queue_; }
    // Message boxes asked for by effects since the last call (flush() fills them; the UI shows them).
    [[nodiscard]] std::vector<ModMessage> take_messages() noexcept { return std::exchange(messages_, {}); }
    [[nodiscard]] std::vector<ModMessage>& message_outbox() noexcept { return messages_; }
    // While muted (Simulation::check's dry run on a copy), call points queue nothing.
    class Mute {
    public:
        explicit Mute(ModHooks* hooks) noexcept : hooks_(hooks) {
            if (hooks_ != nullptr) {
                ++hooks_->muted_;
            }
        }
        Mute(const Mute&) = delete;
        Mute& operator=(const Mute&) = delete;
        Mute(Mute&&) = delete;
        Mute& operator=(Mute&&) = delete;
        ~Mute() {
            if (hooks_ != nullptr) {
                --hooks_->muted_;
            }
        }

    private:
        ModHooks* hooks_;
    };

protected:
    void subscribe(HookId id, bool on = true) noexcept;

private:
    std::uint64_t mask_ = 0;
    std::vector<HookEvent> queue_;
    std::vector<ModMessage> messages_;
    int muted_ = 0;
    bool verify_filters_ = false;
};

namespace hooks {

[[nodiscard]] inline bool active(const RuleOptions& rules, HookId id) noexcept {
    return rules.hooks != nullptr && rules.hooks->subscribed(id);
}

// The filter path once a subscriber exists: range check, purity check, logging.
[[nodiscard]] std::int64_t run_filter(ModHooks& hooks, HookId id, std::int64_t value,
                                      std::initializer_list<std::int64_t> args, const GameState& state);

// Slow paths of the call points below (out of line, so a call point without subscribers stays a bit test).
void queue_event(ModHooks& hooks, HookId id, std::initializer_list<std::int64_t> args);
void post_event(ModHooks& hooks, const Event& event);

// Filter call point: returns `value` unchanged (one bit test) when nobody subscribed.
[[nodiscard]] inline std::int32_t filter(const RuleOptions& rules, HookId id, std::int32_t value,
                                         std::initializer_list<std::int64_t> args, const GameState& state) {
    if (!active(rules, id)) [[likely]] {
        return value;
    }
    return static_cast<std::int32_t>(run_filter(*rules.hooks, id, value, args, state));  // ranges fit i32
}

// Event call point: queues the event when somebody subscribed.
inline void emit(const RuleOptions& rules, HookId id, std::initializer_list<std::int64_t> args) {
    if (!active(rules, id)) [[likely]] {
        return;
    }
    queue_event(*rules.hooks, id, args);
}

// The hook event of a simulation Event (tax_paid -> economy.tax_paid, ...); nullopt when it has none.
[[nodiscard]] std::optional<HookId> hook_of(EventKind kind) noexcept;

// Pushes `event` for the UI and queues its hook event (if any, and subscribed) at the same moment.
inline void post(Events& events, const RuleOptions& rules, const Event& event) {
    events.push_back(event);
    if (rules.hooks != nullptr) [[unlikely]] {
        post_event(*rules.hooks, event);
    }
}

// Validates `effects` against the state and applies all of them, or none (false and `error`). Emits are appended
// to `emitted` with depth `depth` + 1; an emit beyond kMaxEmitDepth makes the transaction invalid.
bool apply_effects(GameState& state, const RuleOptions& rules, std::string_view mod, std::span<const Effect> effects,
                   unsigned depth, std::vector<HookEvent>& emitted, std::string& error,
                   const EffectTargets& targets = {});

// The flush point: dispatches the queued events in order, each handler as one transaction; events emitted by
// handlers are dispatched in the same flush. Messages go to `hooks.message_outbox()`. Returns the number of events
// dispatched.
std::size_t flush(ModHooks& hooks, GameState& state, const RuleOptions& rules, const EffectTargets& targets = {});

}  // namespace hooks

}  // namespace oa4::sim
