// Hook dispatch in the simulation without Lua (M8.8): catalogue, subscriber bitset, filter range and purity checks,
// event order, the flush point before check_game_end, transactional effects, the emit depth limit.
#include "oa4/sim/mod_hooks.hpp"

#include <catch2/catch_test_macros.hpp>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "oa4/sim/commands/command.hpp"
#include "oa4/sim/economy.hpp"
#include "oa4/sim/simulation.hpp"
#include "sim_test_util.hpp"

using namespace oa4::sim;

namespace {

using FilterFn = std::function<std::int64_t(std::int64_t value, std::span<const std::int64_t> args)>;
using HandlerFn = std::function<std::vector<Effect>(const HookEvent& event, const GameState& state)>;

// ModHooks with C++ functions as filters and handlers; records every event it sees.
class TestHooks final : public ModHooks {
public:
    std::map<HookId, FilterFn> filters;
    std::map<HookId, HandlerFn> handlers;
    std::vector<HookEvent> seen;
    std::vector<std::string> refused;
    int filter_calls = 0;

    void on(HookId id) { subscribe(id); }

    std::int64_t run_filter(HookId id, std::int64_t value, std::span<const std::int64_t> args,
                            const GameState& /*state*/) override {
        ++filter_calls;
        const auto found = filters.find(id);
        return found == filters.end() ? value : found->second(value, args);
    }
    void run_event(const HookEvent& event, const GameState& state, EffectSink& sink) override {
        seen.push_back(event);
        const auto found = handlers.find(event.id);
        if (found == handlers.end()) {
            return;
        }
        const std::vector<Effect> effects = found->second(event, state);
        std::string error;
        if (!effects.empty() && !sink.commit("test.mod", effects, error)) {
            refused.push_back(error);
        }
    }
};

Effect book_income(std::int64_t amount) {
    return {.kind = EffectKind::book, .args = {0, 0, amount, 0}};
}

std::size_t count(const std::vector<HookEvent>& events, HookId id) {
    std::size_t n = 0;
    for (const HookEvent& e : events) {
        n += e.id == id ? 1 : 0;
    }
    return n;
}

}  // namespace

TEST_CASE("hook catalogue: unique names in id order, lookup by name", "[sim][hooks]") {
    std::set<std::string_view> names;
    for (std::size_t i = 0; i < hook_catalogue().size(); ++i) {
        const HookInfo& info = hook_catalogue()[i];
        CHECK(static_cast<std::size_t>(info.id) == i);
        CHECK(names.insert(info.name).second);
        CHECK(find_hook(info.name) == &info);
        CHECK_FALSE(info.spec.empty());
        if (info.kind == HookKind::filter) {
            CHECK(info.min <= info.max);
        }
    }
    CHECK(hook_catalogue().size() == kHookCount);
    CHECK(find_hook("economy.bank.rate")->kind == HookKind::filter);
    CHECK(find_hook("vehicle.arrived")->kind == HookKind::event);
    CHECK(find_hook("no.such.hook") == nullptr);
}

TEST_CASE("hooks without subscribers: filters return the vanilla value, nothing is queued", "[sim][hooks]") {
    TestHooks h;
    RuleOptions rules;
    rules.hooks = &h;
    GameState s;
    CHECK(hooks::filter(rules, HookId::economy_bank_rate, 9, {100, 0}, s) == 9);
    hooks::emit(rules, HookId::time_day, {1, 4, 2, 3});
    CHECK(h.filter_calls == 0);
    CHECK_FALSE(h.pending());
    h.on(HookId::time_day);
    hooks::emit(rules, HookId::time_day, {1, 4, 2, 3});
    REQUIRE(h.pending());
    CHECK(h.take_queue().front().args[3] == 3);
}

TEST_CASE("time events in order with the clock; flush every tick", "[sim][hooks]") {
    test::CountingWorld world;
    TestHooks h;
    for (const HookId id : {HookId::time_hour, HookId::time_day, HookId::time_week, HookId::time_month,
                            HookId::time_season, HookId::time_fiscal_year}) {
        h.on(id);
    }
    GameState s;
    s.cash = 5'000'000;
    Simulation sim{s, world};
    sim.set_hooks(&h);
    // 1 April year 1 (Tuesday) .. 1 July: 91 days.
    REQUIRE(test::run_to(sim, 7, 1, 1));
    CHECK(count(h.seen, HookId::time_day) == 91);
    CHECK(count(h.seen, HookId::time_hour) == 91 * 24 + 1);
    CHECK(count(h.seen, HookId::time_month) == 3);
    CHECK(count(h.seen, HookId::time_week) == 13);
    CHECK(count(h.seen, HookId::time_season) == 1);  // July: season 1
    CHECK(count(h.seen, HookId::time_fiscal_year) == 0);
    CHECK_FALSE(h.pending());
    // The day event of 1 July carries the new date.
    const auto last_day =
        std::find_if(h.seen.rbegin(), h.seen.rend(), [](const HookEvent& e) { return e.id == HookId::time_day; });
    CHECK(last_day->args[1] == 7);
    CHECK(last_day->args[2] == 1);
}

TEST_CASE("filters: out-of-range results and impure filters fall back to the vanilla value", "[sim][hooks]") {
    TestHooks h;
    h.on(HookId::economy_bank_rate);
    RuleOptions rules;
    rules.hooks = &h;
    GameState s;
    h.filters[HookId::economy_bank_rate] = [](std::int64_t v, std::span<const std::int64_t>) { return v + 3; };
    CHECK(hooks::filter(rules, HookId::economy_bank_rate, 7, {100, 0}, s) == 10);
    h.filters[HookId::economy_bank_rate] = [](std::int64_t, std::span<const std::int64_t>) { return 500; };
    CHECK(hooks::filter(rules, HookId::economy_bank_rate, 7, {100, 0}, s) == 7);  // range 0..99
    int counter = 0;
    h.filters[HookId::economy_bank_rate] = [&counter](std::int64_t v, std::span<const std::int64_t>) {
        return v + (++counter % 2);  // hidden state: not pure
    };
    CHECK(hooks::filter(rules, HookId::economy_bank_rate, 7, {100, 0}, s) == 8);  // unnoticed without the check
    h.set_verify_filters(true);
    CHECK(hooks::filter(rules, HookId::economy_bank_rate, 7, {100, 0}, s) == 7);
    h.filters[HookId::economy_bank_rate] = [](std::int64_t v, std::span<const std::int64_t>) { return v + 1; };
    CHECK(hooks::filter(rules, HookId::economy_bank_rate, 7, {100, 0}, s) == 8);  // pure: passes the check
}

TEST_CASE("bank filters change the opening check and the rate", "[sim][hooks]") {
    TestHooks h;
    h.on(HookId::economy_bank_open);
    h.on(HookId::economy_bank_rate);
    h.filters[HookId::economy_bank_open] = [](std::int64_t, std::span<const std::int64_t>) { return 1; };
    h.filters[HookId::economy_bank_rate] = [](std::int64_t v, std::span<const std::int64_t> a) {
        CHECK(a[0] == 100);  // economy index
        return v + 2;
    };
    test::CountingWorld world;
    GameState s;
    s.hour = 20;  // after office hours: vanilla refuses
    s.office_hours = 1;
    Simulation sim{s, world};
    CHECK_FALSE(sim.check(cmd::BankOpen{}).ok());
    sim.set_hooks(&h);
    const cmd::Result r = sim.check(cmd::BankOpen{});
    CHECK(r.ok());
    CHECK(r.code == 7 + 2);  // clamp(100 * 7 / 100, 6, 14) + 2
}

TEST_CASE("flush point before check_game_end: a tax_paid handler saves the game in the same tick", "[sim][hooks]") {
    const auto run = [](TestHooks* h) {
        test::CountingWorld world;
        GameState s;
        s.month = 5;
        s.day = 31;
        s.weekday = 5;
        s.cash = 1000;
        s.tax_due = 5000;
        Simulation sim{s, world};
        sim.set_hooks(h);
        (void)test::run_to(sim, 6, 1, 10);
        return sim.outcome();
    };
    CHECK(run(nullptr) == Outcome::lost);
    TestHooks h;
    h.on(HookId::economy_tax_paid);
    h.on(HookId::game_lost);
    h.handlers[HookId::economy_tax_paid] = [](const HookEvent& e, const GameState&) {
        return std::vector<Effect>{book_income(e.args[0] * 2)};
    };
    CHECK(run(&h) == Outcome::running);
    CHECK(count(h.seen, HookId::economy_tax_paid) == 1);
    CHECK(count(h.seen, HookId::game_lost) == 0);
}

TEST_CASE("game.end_check filter and game.lost dispatched at once", "[sim][hooks]") {
    test::CountingWorld world;
    GameState s;
    s.cash = 0;  // lost at the first new hour
    TestHooks h;
    h.on(HookId::game_lost);
    {
        Simulation sim{s, world};
        sim.set_hooks(&h);
        CHECK(sim.run_ticks(kTicksPerHour) == Outcome::lost);
        REQUIRE(count(h.seen, HookId::game_lost) == 1);
        CHECK(h.seen.back().args[1] == 0);  // reason: cash
    }
    TestHooks keep;
    keep.on(HookId::game_end_check);
    keep.filters[HookId::game_end_check] = [](std::int64_t, std::span<const std::int64_t>) { return 0; };
    Simulation sim{s, world};
    sim.set_hooks(&keep);
    CHECK(sim.run_ticks(2 * kTicksPerHour) == Outcome::running);
    for (const Event& e : sim.take_events()) {
        CHECK(e.kind != EventKind::game_lost);
    }
    keep.filters[HookId::game_end_check] = [](std::int64_t, std::span<const std::int64_t>) { return 2; };
    sim.state().cash = 5'000'000;
    CHECK(sim.run_ticks(kTicksPerHour) == Outcome::lost);
    const Events events = sim.take_events();
    REQUIRE_FALSE(events.empty());
    CHECK(events.back().kind == EventKind::game_lost);
    CHECK(events.back().b == kLostByMod);
}

TEST_CASE("effects: one invalid effect refuses the handler's whole transaction", "[sim][hooks]") {
    GameState s;
    s.cash = 1000;
    RuleOptions rules;
    std::vector<HookEvent> emitted;
    std::string error;
    const std::vector<Effect> bad{book_income(500), {.kind = EffectKind::book, .args = {7, 0, 1, 0}}};
    CHECK_FALSE(hooks::apply_effects(s, rules, "m", bad, 0, emitted, error));
    CHECK(s.cash == 1000);
    CHECK(error.find("category") != std::string::npos);
    const std::vector<Effect> good{book_income(500),
                                   {.kind = EffectKind::set_economy_index, .args = {1000, 0, 0, 0}},
                                   {.kind = EffectKind::set_bank_closed, .args = {1, 0, 0, 0}},
                                   {.kind = EffectKind::emit, .args = {5, 0, 0, 0}, .name = "m.ping"}};
    CHECK(hooks::apply_effects(s, rules, "m", good, 0, emitted, error));
    CHECK(s.cash == 1500);
    CHECK(s.income[0][0][0] == 500);
    CHECK(s.economy_index == rules.params.index_max);  // clamped
    CHECK(s.flag_bank_closed);
    REQUIRE(emitted.size() == 1);
    CHECK(emitted[0].depth == 1);
    const std::vector<Effect> foreign{{.kind = EffectKind::emit, .name = "other.ping"}};
    CHECK_FALSE(hooks::apply_effects(s, rules, "m", foreign, 0, emitted, error));
    const std::vector<Effect> negative{book_income(-1)};
    CHECK_FALSE(hooks::apply_effects(s, rules, "m", negative, 0, emitted, error));
}

TEST_CASE("mod events emitted in a flush are dispatched in the same flush, up to depth 8", "[sim][hooks]") {
    TestHooks h;
    h.on(HookId::time_day);
    h.on(HookId::mod_event);
    int pings = 0;
    h.handlers[HookId::time_day] = [](const HookEvent&, const GameState&) {
        return std::vector<Effect>{{.kind = EffectKind::emit, .name = "test.mod.ping"}};
    };
    h.handlers[HookId::mod_event] = [&pings](const HookEvent& e, const GameState&) {
        ++pings;
        return std::vector<Effect>{{.kind = EffectKind::emit, .args = {e.args[0] + 1, 0, 0, 0}, .name = e.name}};
    };
    test::CountingWorld world;
    Simulation sim{GameState{}, world};
    sim.set_hooks(&h);
    REQUIRE(test::run_to(sim, 4, 2, 1));  // one day
    CHECK(pings == static_cast<int>(kMaxEmitDepth));
    CHECK(h.refused.size() == 1);  // the ninth emit
    CHECK_FALSE(h.pending());
}

TEST_CASE("command events after execution; check() queues nothing", "[sim][hooks]") {
    TestHooks h;
    h.on(HookId::economy_loan_taken);
    test::CountingWorld world;
    GameState s;
    s.hour = 10;
    s.office_hours = 0;
    s.aktiva.fill(10'000'000);
    Simulation sim{s, world};
    sim.set_hooks(&h);
    REQUIRE(sim.execute_now(cmd::BankOpen{}).ok());
    const cmd::Command loan = cmd::LoanTake{.amount = 100'000, .term = 1};
    REQUIRE(sim.check(loan).ok());
    CHECK_FALSE(h.pending());
    REQUIRE(sim.execute_now(loan).ok());
    REQUIRE(h.pending());
    (void)sim.tick();
    REQUIRE(count(h.seen, HookId::economy_loan_taken) == 1);
    CHECK(h.seen.front().args[1] == 100'000);
}

// Security review M8.13: a mod must not flood the game through effects (the instruction budget is per call).
TEST_CASE("effects: per-call limits on effects, emits and messages", "[sim][hooks][security]") {
    GameState s;
    RuleOptions rules;
    std::vector<HookEvent> emitted;
    std::vector<ModMessage> outbox;
    std::string error;
    const EffectTargets targets{.net = nullptr, .city = nullptr, .messages = &outbox};
    const std::int64_t start = s.cash;
    std::vector<Effect> many(kMaxEffectsPerCall + 1, book_income(1));
    CHECK_FALSE(hooks::apply_effects(s, rules, "m", many, 0, emitted, error, targets));
    CHECK(error.find("effects in one handler call") != std::string::npos);
    CHECK(s.cash == start);
    many.pop_back();
    CHECK(hooks::apply_effects(s, rules, "m", many, 0, emitted, error, targets));

    const std::vector<Effect> emits(kMaxEmitsPerCall + 1, {.kind = EffectKind::emit, .name = "m.ping"});
    CHECK_FALSE(hooks::apply_effects(s, rules, "m", emits, 0, emitted, error, targets));
    CHECK(error.find("emits") != std::string::npos);

    const std::vector<Effect> messages(kMaxMessagesPerCall + 1, {.kind = EffectKind::message, .name = "hello"});
    CHECK_FALSE(hooks::apply_effects(s, rules, "m", messages, 0, emitted, error, targets));
    CHECK(error.find("messages") != std::string::npos);
    CHECK(outbox.empty());

    // The outbox holds at most kMaxPendingMessages; later ones are dropped, the transaction still applies.
    const std::vector<Effect> one{{.kind = EffectKind::message, .name = "hello"}, book_income(1)};
    const std::int64_t cash = s.cash;
    for (std::size_t i = 0; i < kMaxPendingMessages + 5; ++i) {
        CHECK(hooks::apply_effects(s, rules, "m", one, 0, emitted, error, targets));
    }
    CHECK(outbox.size() == kMaxPendingMessages);
    CHECK(s.cash == cash + static_cast<std::int64_t>(kMaxPendingMessages) + 5);
}

TEST_CASE("flush: an emit fan-out stops at kMaxFlushEvents instead of k^8 handler calls", "[sim][hooks][security]") {
    TestHooks h;
    h.on(HookId::mod_event);
    std::size_t calls = 0;
    h.handlers[HookId::mod_event] = [&calls](const HookEvent& e, const GameState&) {
        ++calls;
        return std::vector<Effect>(kMaxEmitsPerCall, {.kind = EffectKind::emit, .name = e.name});
    };
    h.queue({.id = HookId::mod_event, .args = {}, .name = "test.mod.bomb", .depth = 0});
    GameState s;
    RuleOptions rules;
    const std::size_t done = hooks::flush(h, s, rules);
    CHECK(done == kMaxFlushEvents);
    CHECK(calls == kMaxFlushEvents);
    CHECK_FALSE(h.pending());
}
