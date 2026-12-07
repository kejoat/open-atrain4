#include "oa4/sim/mod_hooks.hpp"

#include <algorithm>
#include <format>
#include <limits>
#include <utility>

#include "oa4/core/log.hpp"
#include "oa4/sim/city/news.hpp"
#include "oa4/sim/city/state.hpp"
#include "oa4/sim/economy.hpp"
#include "oa4/sim/transport/network.hpp"

namespace oa4::sim {

namespace {

constexpr std::int64_t kI32Min = std::numeric_limits<std::int32_t>::min();
constexpr std::int64_t kI32Max = std::numeric_limits<std::int32_t>::max();
constexpr std::int64_t kMaxBooking = 999'999'999;  // largest amount one effect may book (the bank's input limit)

constexpr HookInfo event(HookId id, std::string_view name, std::string_view spec,
                         std::array<std::string_view, kHookArgs> args) {
    return {.id = id, .name = name, .kind = HookKind::event, .spec = spec, .args = args, .min = 0, .max = 0};
}
constexpr HookInfo filter(HookId id, std::string_view name, std::string_view spec,
                          std::array<std::string_view, kHookArgs> args, std::int64_t min, std::int64_t max) {
    return {.id = id, .name = name, .kind = HookKind::filter, .spec = spec, .args = args, .min = min, .max = max};
}

using H = HookId;
constexpr std::array<HookInfo, kHookCount> kCatalogue{{
    event(H::time_hour, "time.hour", "main-loop.md Hourly", {"year", "month", "day", "hour"}),
    event(H::time_day, "time.day", "main-loop.md Daily", {"year", "month", "day", "weekday"}),
    event(H::time_week, "time.week", "main-loop.md Daily (weekday wrap)", {"year", "month", "day", ""}),
    event(H::time_month, "time.month", "main-loop.md Daily", {"year", "month", "", ""}),
    event(H::time_fiscal_year, "time.fiscal_year", "economy.md 7", {"year", "", "", ""}),
    event(H::time_season, "time.season", "main-loop.md Daily", {"season", "", "", ""}),
    filter(H::economy_tax_due, "economy.tax.due", "economy.md 7 step 4, 8", {"liabilities", "loans", "", ""}, kI32Min,
           kI32Max),
    filter(H::economy_tax_pay, "economy.tax.pay", "economy.md 8", {"due", "cash", "", ""}, kI32Min, kI32Max),
    event(H::economy_tax_paid, "economy.tax_paid", "economy.md 8", {"amount", "", "", ""}),
    filter(H::economy_bank_open, "economy.bank.open", "economy.md 9.1", {"day_type", "office_hours", "refusal", ""}, 0,
           1),
    filter(H::economy_bank_rate, "economy.bank.rate", "economy.md 9.2", {"economy_index", "surcharge", "", ""}, 0, 99),
    filter(H::economy_bank_limit, "economy.bank.limit", "economy.md 9.2", {"aktiva", "loans", "", ""}, kI32Min,
           kI32Max),
    event(H::economy_loan_taken, "economy.loan_taken", "economy.md 9.3", {"slot", "amount", "interest", ""}),
    event(H::economy_loan_repaid, "economy.loan_repaid", "economy.md 9.4", {"slot", "amount", "", ""}),
    event(H::economy_loan_reminder, "economy.loan_reminder", "economy.md 9.4", {"slot", "due", "", ""}),
    filter(H::economy_deposit_interest, "economy.deposit_interest", "economy.md 9.5", {"min_cash", "", "", ""}, kI32Min,
           kI32Max),
    filter(H::economy_dividend_rate, "economy.dividend_rate", "economy.md 9.6", {"company", "price", "last_price", ""},
           0, 100),
    event(H::economy_interest_paid, "economy.interest_paid", "economy.md 9.5", {"amount", "", "", ""}),
    event(H::economy_dividends_paid, "economy.dividends_paid", "economy.md 9.6", {"amount", "", "", ""}),
    event(H::economy_annual_report, "economy.annual_report", "economy.md 7", {"profit", "text", "", ""}),
    event(H::economy_milestone, "economy.milestone", "economy.md 11", {"billions", "", "", ""}),
    filter(H::economy_monthly_result, "economy.monthly_result", "economy.md 4, city-and-market.md 3.3",
           {"subsidiary", "turnover", "", ""}, kI32Min, kI32Max),
    filter(H::game_end_check, "game.end_check", "economy.md 11", {"cash", "year_overflow", "", ""}, 0, 2),
    event(H::game_won, "game.won", "economy.md 11", {"cash", "", "", ""}),
    event(H::game_lost, "game.lost", "economy.md 11", {"cash", "reason", "", ""}),
    filter(H::vehicle_revenue, "vehicle.revenue", "transport.md 4.6", {"slot", "station", "load", ""}, 0, kMaxBooking),
    filter(H::vehicle_running_cost, "vehicle.running_cost", "transport.md 4.4 step 1", {"slot", "cars", "", ""}, 0,
           kMaxBooking),
    event(H::vehicle_arrived, "vehicle.arrived", "transport.md 4.6", {"slot", "station", "unloaded", "revenue"}),
    event(H::vehicle_departed, "vehicle.departed", "transport.md 4.6", {"slot", "station", "load", ""}),
    event(H::vehicle_blocked, "vehicle.blocked", "transport.md 4.7 (news 3)", {"slot", "", "", ""}),
    event(H::vehicle_bought, "vehicle.bought", "transport.md 6.1", {"slot", "model", "price", ""}),
    event(H::vehicle_sold, "vehicle.sold", "transport.md 6.1", {"slot", "price", "", ""}),
    event(H::construction_built, "construction.built", "transport.md 3.8", {"command", "x", "y", "cost"}),
    event(H::construction_removed, "construction.removed", "transport.md 3.8, 6.2", {"command", "x", "y", "cost"}),
    event(H::city_grew, "city.grew", "city-and-market.md 1.3", {"x", "y", "level", "building"}),
    filter(H::market_prices, "market.prices", "city-and-market.md 4.3", {"company", "old_price", "", ""}, 0, 65'535),
    event(H::market_weekly, "market.weekly", "city-and-market.md 4.5", {"", "", "", ""}),
    event(H::market_broker_event, "market.broker_event", "city-and-market.md 4.7", {"text", "", "", ""}),
    filter(H::news_fire, "news.fire", "city-and-market.md 6.2", {"news", "", "", ""}, 0, 149),
    event(H::news_fired, "news.fired", "city-and-market.md 6.2", {"news", "", "", ""}),
    event(H::mod_event, "mod.event", "mod-api.md 4.2 (oa4.events.emit)", {"", "", "", ""}),
    filter(H::construction_price, "construction.price", "transport.md 3.8.2-3.8.5",
           {"tool", "cells", "level", "remove"}, 0, kMaxBooking),
}};

constexpr bool catalogue_in_order() {
    for (std::size_t i = 0; i < kCatalogue.size(); ++i) {
        if (static_cast<std::size_t>(kCatalogue[i].id) != i) {
            return false;
        }
    }
    return true;
}
static_assert(catalogue_in_order(), "hook catalogue must list the hooks in HookId order");

}  // namespace

std::span<const HookInfo> hook_catalogue() noexcept {
    return kCatalogue;
}

const HookInfo& hook_info(HookId id) noexcept {
    return kCatalogue[static_cast<std::size_t>(id)];
}

const HookInfo* find_hook(std::string_view name) noexcept {
    const auto found = std::ranges::find(kCatalogue, name, &HookInfo::name);
    return found == kCatalogue.end() ? nullptr : &*found;
}

std::string_view to_string(HookId id) noexcept {
    return static_cast<std::size_t>(id) < kHookCount ? hook_info(id).name : std::string_view{"?"};
}

void ModHooks::subscribe(HookId id, bool on) noexcept {
    const std::uint64_t bit = std::uint64_t{1} << static_cast<unsigned>(id);
    mask_ = on ? (mask_ | bit) : (mask_ & ~bit);
}

void ModHooks::queue(HookEvent event) {
    if (muted_ > 0) {
        return;
    }
    queue_.push_back(std::move(event));
}

std::vector<HookEvent> ModHooks::take_queue() noexcept {
    return std::exchange(queue_, {});
}

namespace hooks {

std::int64_t run_filter(ModHooks& hooks, HookId id, std::int64_t value, std::initializer_list<std::int64_t> args,
                        const GameState& state) {
    const HookInfo& info = hook_info(id);
    const std::span<const std::int64_t> view(args.begin(), args.size());
    const std::int64_t result = hooks.run_filter(id, value, view, state);
    if (result < info.min || result > info.max) {
        OA4_LOG_ERROR("mods", "filter {}: result {} outside [{}, {}] (vanilla {}); the vanilla value is used",
                      info.name, result, info.min, info.max, value);
        return value;
    }
    if (hooks.verify_filters()) {
        const std::int64_t again = hooks.run_filter(id, value, view, state);
        if (again != result) {
            OA4_LOG_ERROR("mods",
                          "filter {} is not pure: two calls with value {} returned {} and {}; the vanilla value is "
                          "used",
                          info.name, value, result, again);
            return value;
        }
    }
    if (result != value) {
        OA4_LOG_DEBUG("mods", "filter {}: {} -> {} ({}-{}-{} {}:{:03})", info.name, value, result, state.year,
                      state.month, state.day, state.hour, state.sub_tick);
    }
    return result;
}

std::optional<HookId> hook_of(EventKind kind) noexcept {
    switch (kind) {
        case EventKind::loan_reminder:
            return HookId::economy_loan_reminder;
        case EventKind::loan_repaid:
            return HookId::economy_loan_repaid;
        case EventKind::tax_paid:
            return HookId::economy_tax_paid;
        case EventKind::interest_paid:
            return HookId::economy_interest_paid;
        case EventKind::dividends_paid:
            return HookId::economy_dividends_paid;
        case EventKind::annual_report:
            return HookId::economy_annual_report;
        case EventKind::milestone:
            return HookId::economy_milestone;
        case EventKind::news:
            return HookId::news_fired;
        case EventKind::market_message:
            return HookId::market_broker_event;
        case EventKind::transport_news:
            return HookId::vehicle_blocked;
        // game_won / game_lost are queued by the tick after the game.end_check filter; the season by the clock step.
        case EventKind::season_changed:
        case EventKind::game_won:
        case EventKind::game_lost:
        case EventKind::takeover_warning:
        case EventKind::milestone2:
        case EventKind::holiday_greeting:
            return std::nullopt;
    }
    return std::nullopt;
}

void queue_event(ModHooks& hooks, HookId id, std::initializer_list<std::int64_t> args) {
    HookEvent event{.id = id};
    std::size_t i = 0;
    for (const std::int64_t a : args) {
        if (i < kHookArgs) {
            event.args[i++] = a;
        }
    }
    hooks.queue(std::move(event));
}

void post_event(ModHooks& hooks, const Event& event) {
    const std::optional<HookId> id = hook_of(event.kind);
    if (!id || !hooks.subscribed(*id)) {
        return;
    }
    // Payload order as in the catalogue: the Event's a/b are not always in that order.
    switch (event.kind) {
        case EventKind::loan_repaid:  // a = amount, b = slot
            queue_event(hooks, *id, {event.b, event.a});
            break;
        case EventKind::transport_news:  // a = news id (3), b = slot
            queue_event(hooks, *id, {event.b});
            break;
        case EventKind::news:  // a = news id; b = portrait flags for the message box, not part of the payload
            queue_event(hooks, *id, {event.a});
            break;
        default:
            queue_event(hooks, *id, {event.a, event.b});
            break;
    }
}

namespace {

constexpr std::int64_t kMaxNews = 149;
constexpr std::int64_t kGrowthSites = 100;       // 60 stations, 40 bus stops (city-and-market.md 1.1)
constexpr std::int64_t kMaxGrowthStep = 30'000;  // the stop statistics' cap (transport::kStatMax)
constexpr std::size_t kMaxTextKey = 64;

std::string check_effect(const GameState& /*state*/, std::string_view mod, const Effect& e, unsigned depth,
                         const EffectTargets& targets) {
    switch (e.kind) {
        case EffectKind::message:
            if (e.name.empty() || e.name.size() > kMaxTextKey) {
                return std::format("message: text key '{}' must have 1..{} characters", e.name, kMaxTextKey);
            }
            return {};
        case EffectKind::news_fire:
            if (e.args[0] < 1 || e.args[0] > kMaxNews) {
                return std::format("news_fire: news id {} outside 1..{}", e.args[0], kMaxNews);
            }
            if (targets.city == nullptr) {
                return "news_fire: no city model attached";
            }
            return {};
        case EffectKind::growth_budget: {
            if (e.args[0] < 0 || e.args[0] >= kGrowthSites) {
                return std::format("growth_budget: site {} outside 0..{}", e.args[0], kGrowthSites - 1);
            }
            if (e.args[1] < -kMaxGrowthStep || e.args[1] > kMaxGrowthStep) {
                return std::format("growth_budget: amount {} outside -{}..{}", e.args[1], kMaxGrowthStep,
                                   kMaxGrowthStep);
            }
            if (targets.net == nullptr) {
                return "growth_budget: no transport network attached";
            }
            const bool bus = e.args[0] >= 60;
            const auto idx = static_cast<std::size_t>(bus ? e.args[0] - 60 : e.args[0]);
            const transport::StopTable& tab = bus ? targets.net->bus_stops : targets.net->stations;
            if (idx >= tab.count() || !tab.active(idx)) {
                return std::format("growth_budget: site {} has no {}", e.args[0], bus ? "bus stop" : "station");
            }
            return {};
        }
        case EffectKind::book:
            if (e.args[0] < 0 || e.args[0] > 2) {
                return std::format("book: category {} not 0..2", e.args[0]);
            }
            if (e.args[1] != 0 && e.args[1] != 1) {
                return std::format("book: kind {} not 0 (income) / 1 (expense)", e.args[1]);
            }
            if (e.args[2] < 0 || e.args[2] > kMaxBooking) {
                return std::format("book: amount {} outside 0..{}", e.args[2], kMaxBooking);
            }
            return {};
        case EffectKind::set_economy_index:
            if (e.args[0] < kI32Min || e.args[0] > kI32Max) {
                return std::format("set_economy_index: {} not an i32", e.args[0]);
            }
            return {};
        case EffectKind::set_bank_closed:
            if (e.args[0] != 0 && e.args[0] != 1) {
                return std::format("set_bank_closed: {} not 0 / 1", e.args[0]);
            }
            return {};
        case EffectKind::emit: {
            if (e.name.size() <= mod.size() + 1 || !e.name.starts_with(mod) || e.name[mod.size()] != '.' ||
                e.name.size() > 128) {
                return std::format("emit: event name '{}' must be '{}.<name>' (at most 128 characters)", e.name, mod);
            }
            if (depth + 1 > kMaxEmitDepth) {
                return std::format("emit: '{}' exceeds the emit depth {} of one flush; dropped", e.name, kMaxEmitDepth);
            }
            return {};
        }
    }
    return std::format("unknown effect kind {}", static_cast<int>(e.kind));
}

}  // namespace

bool apply_effects(GameState& state, const RuleOptions& rules, std::string_view mod, std::span<const Effect> effects,
                   unsigned depth, std::vector<HookEvent>& emitted, std::string& error, const EffectTargets& targets) {
    const auto count = [&](EffectKind kind) {
        return static_cast<std::size_t>(std::ranges::count(effects, kind, &Effect::kind));
    };
    if (effects.size() > kMaxEffectsPerCall) {
        error = std::format("{} effects in one handler call, at most {}", effects.size(), kMaxEffectsPerCall);
        return false;
    }
    if (const std::size_t n = count(EffectKind::emit); n > kMaxEmitsPerCall) {
        error = std::format("{} emits in one handler call, at most {}", n, kMaxEmitsPerCall);
        return false;
    }
    if (const std::size_t n = count(EffectKind::message); n > kMaxMessagesPerCall) {
        error = std::format("{} messages in one handler call, at most {}", n, kMaxMessagesPerCall);
        return false;
    }
    for (const Effect& e : effects) {
        if (std::string why = check_effect(state, mod, e, depth, targets); !why.empty()) {
            error = std::move(why);
            return false;
        }
    }
    for (const Effect& e : effects) {
        switch (e.kind) {
            case EffectKind::book: {
                const auto cat = static_cast<Category>(e.args[0]);
                const auto amount = static_cast<std::int32_t>(e.args[2]);
                if (e.args[1] == 0) {
                    economy::book_income(state, cat, amount);
                } else {
                    economy::book_expense(state, cat, amount);
                }
                OA4_LOG_DEBUG("mods", "effect by {}: book {} {} cat {} -> cash {}", mod,
                              e.args[1] == 0 ? "income" : "expense", amount, e.args[0], state.cash);
                break;
            }
            case EffectKind::set_economy_index: {
                const std::int64_t v =
                    std::clamp<std::int64_t>(e.args[0], rules.params.index_min, rules.params.index_max);
                OA4_LOG_DEBUG("mods", "effect by {}: economy index {} -> {} (asked {})", mod, state.economy_index, v,
                              e.args[0]);
                state.economy_index = static_cast<std::int16_t>(v);
                break;
            }
            case EffectKind::set_bank_closed:
                OA4_LOG_DEBUG("mods", "effect by {}: bank closed {} -> {}", mod, state.flag_bank_closed,
                              e.args[0] != 0);
                state.flag_bank_closed = e.args[0] != 0;
                break;
            case EffectKind::emit:
                OA4_LOG_DEBUG("mods", "effect by {}: emit {} ({}, {}, {}, {}) depth {}", mod, e.name, e.args[0],
                              e.args[1], e.args[2], e.args[3], depth + 1);
                emitted.push_back({.id = HookId::mod_event, .args = e.args, .name = e.name, .depth = depth + 1});
                break;
            case EffectKind::message:
                OA4_LOG_DEBUG("mods", "effect by {}: message '{}' ({}, {}, {}, {}){}", mod, e.name, e.args[0],
                              e.args[1], e.args[2], e.args[3],
                              targets.messages == nullptr ? " dropped: no outbox" : "");
                if (targets.messages != nullptr && targets.messages->size() >= kMaxPendingMessages) {
                    OA4_LOG_WARN("mods", "effect by {}: message '{}' dropped: {} messages already wait for the player",
                                 mod, e.name, targets.messages->size());
                } else if (targets.messages != nullptr) {
                    targets.messages->push_back({.mod = std::string(mod), .key = e.name, .args = e.args});
                }
                break;
            case EffectKind::news_fire: {
                const unsigned fired = city::news_event(*targets.city, state, static_cast<unsigned>(e.args[0]));
                OA4_LOG_DEBUG("mods", "effect by {}: news {} -> fired {}", mod, e.args[0], fired);
                break;
            }
            case EffectKind::growth_budget: {
                const bool bus = e.args[0] >= 60;
                const auto idx = static_cast<std::size_t>(bus ? e.args[0] - 60 : e.args[0]);
                transport::StopTable& tab = bus ? targets.net->bus_stops : targets.net->stations;
                const std::int64_t old = tab.stat(idx, transport::kStatGrowth);
                const std::int64_t v = std::clamp<std::int64_t>(old + e.args[1], 0, transport::kStatMax);
                tab.set_stat(idx, transport::kStatGrowth, static_cast<std::uint16_t>(v));
                OA4_LOG_DEBUG("mods", "effect by {}: growth budget of site {} {} -> {}", mod, e.args[0], old, v);
                break;
            }
        }
    }
    return true;
}

namespace {

class Applier final : public EffectSink {
public:
    Applier(GameState& state, const RuleOptions& rules, std::vector<HookEvent>& emitted, const EffectTargets& targets)
        : state_(&state), rules_(&rules), emitted_(&emitted), targets_(targets) {}
    void set_depth(unsigned depth) noexcept { depth_ = depth; }
    bool commit(std::string_view mod, std::span<const Effect> effects, std::string& error) override {
        return apply_effects(*state_, *rules_, mod, effects, depth_, *emitted_, error, targets_);
    }

private:
    GameState* state_;
    const RuleOptions* rules_;
    std::vector<HookEvent>* emitted_;
    EffectTargets targets_;
    unsigned depth_ = 0;
};

}  // namespace

std::size_t flush(ModHooks& hooks, GameState& state, const RuleOptions& rules, const EffectTargets& targets) {
    std::vector<HookEvent> batch = hooks.take_queue();
    std::vector<HookEvent> emitted;
    EffectTargets t = targets;
    if (t.messages == nullptr) {
        t.messages = &hooks.message_outbox();
    }
    Applier sink(state, rules, emitted, t);
    std::size_t done = 0;
    std::size_t dropped = 0;  // emits beyond kMaxFlushEvents
    // `batch` grows while it is walked: emits and events that effects raise go behind the current event.
    for (std::size_t i = 0; i < batch.size(); ++i) {
        const HookEvent event = batch[i];  // copy: the vector may reallocate below
        sink.set_depth(event.depth);
        hooks.run_event(event, state, sink);
        ++done;
        for (HookEvent& e : emitted) {
            if (batch.size() >= kMaxFlushEvents) {
                // Deterministic: the same events are dropped on every run (the order of the batch is fixed).
                if (dropped++ == 0) {
                    OA4_LOG_ERROR("mods",
                                  "flush: mod event '{}' and later emits dropped: {} events in one flush ({}-{}-{} "
                                  "{}:00)",
                                  e.name, batch.size(), state.year, state.month, state.day, state.hour);
                }
                continue;
            }
            batch.push_back(std::move(e));
        }
        emitted.clear();
        for (HookEvent& e : hooks.take_queue()) {
            batch.push_back(std::move(e));
        }
    }
    if (done != 0) {
        OA4_LOG_TRACE("mods", "flush: {} events ({}-{}-{} {}:{:03})", done, state.year, state.month, state.day,
                      state.hour, state.sub_tick);
    }
    return done;
}

}  // namespace hooks

}  // namespace oa4::sim
