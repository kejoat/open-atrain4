#pragma once
// Lua 5.5 sandbox for mod scripts (design docs/design/mod-api.md section 4, decisions D1, D5, D9).
//
// One Sandbox = one lua_State for one mod in one context (sim or ui). It owns the allowed standard library, the
// mod-local text-only require(), the per-call instruction budget and the memory cap. Every call into Lua goes through
// call()/run(), which run protected, classify the outcome and apply the error policy: after `max_errors` errors, or
// at once on a budget or memory abort, the sandbox is suspended and refuses further calls (D5). Every call runs inside
// a breadcrumb scope "mod_hook" (mod, version, context, hook) for crash reports; every failed call is logged with its
// error record (mod_errors.hpp) in the mod's own log module "mods.<id>".
//
//   oa4::scripting::Sandbox box({.mod_id = "demo", .context = Context::sim, .source = files});
//   box.run("main.lua", text);                     // defines the mod's functions
//   box.call("on_month", push_args, read_results);  // one hook call, budget re-armed

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>

struct lua_State;

namespace oa4::log {
class Module;
}

namespace oa4::scripting {

enum class Context : std::uint8_t {
    sim,  // deterministic: restricted math, string.format without platform-dependent floats
    ui,   // presentation only: adds the full math library
};

[[nodiscard]] std::string_view to_string(Context context) noexcept;

// Instructions between two count-hook checks; budgets are enforced with this granularity.
inline constexpr std::uint64_t kHookInterval = 1000;

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct Limits {
    std::uint64_t instruction_budget = 10'000'000;           // per call (design 4.4)
    std::size_t memory_cap = std::size_t{64} * 1024 * 1024;  // per state, bytes
    int max_errors = 3;                                      // D5: suspend after this many script errors
    std::size_t max_string = std::size_t{1} * 1024 * 1024;   // longest Lua string, bytes (longer: memory abort)
};

// Returns the text of a file of the same mod package (path relative to the package root, '/' separated, e.g.
// "scripts/util.lua"), or nullopt if there is no such file.
using ScriptSource = std::function<std::optional<std::string>(std::string_view path)>;
// Receives the text of print() calls; the default writes it to the log at INFO.
using PrintSink = std::function<void(std::string_view text)>;

struct SandboxConfig {
    std::string mod_id{};
    std::string version{};  // the mod's version, for logs and suspension notices
    Context context = Context::sim;
    Limits limits{};
    ScriptSource source{};  // for require(); empty = require() always fails
    PrintSink print{};
};
// NOLINTEND(readability-redundant-member-init)

enum class Outcome : std::uint8_t {
    ok,
    error,            // a Lua error (counts towards max_errors)
    budget_exceeded,  // instruction budget used up: suspended at once
    memory_exceeded,  // memory cap hit: suspended at once
    suspended,        // not run: the sandbox was suspended before
};

[[nodiscard]] std::string_view to_string(Outcome outcome) noexcept;

// NOLINTBEGIN(readability-redundant-member-init)
struct CallResult {
    Outcome outcome = Outcome::ok;
    std::string message{};         // Lua error message ("main.lua:3: boom"), empty on success
    std::string traceback{};       // Lua stack traceback at the error, if one could be built
    std::uint64_t instructions{};  // VM instructions of this call, in steps of kHookInterval

    [[nodiscard]] bool ok() const noexcept { return outcome == Outcome::ok; }
};
// NOLINTEND(readability-redundant-member-init)

// Pushes the call's arguments onto the stack and returns how many it pushed.
using PushArgs = std::function<int(lua_State* lua)>;
// Reads `count` results that start at stack index `first`. Runs inside the protected call: it may raise Lua errors
// (luaL_check*), which are reported like script errors.
using ReadResults = std::function<void(lua_State* lua, int first, int count)>;
// Runs arbitrary host code inside the protected call (see Sandbox::protect).
using HostBlock = std::function<void(lua_State* lua)>;

// NOLINTBEGIN(readability-redundant-member-init)
// What an error record says about a call besides the error: its arguments and the game date ("" if none).
struct CallDetails {
    std::string args{};  // "year=1 month=5"
    std::string date{};  // "001-05-01 00:00 tick 0"
};
// NOLINTEND(readability-redundant-member-init)

// Non-owning callable that builds the CallDetails of a call; invoked only when the call fails, so calls that succeed
// format nothing. Pass a lambda directly as the argument of protect(); never store a DescribeCall.
class DescribeCall {
public:
    DescribeCall() noexcept = default;
    template <class F>
        requires(!std::is_same_v<std::remove_cvref_t<F>, DescribeCall> && std::is_invocable_r_v<CallDetails, const F&>)
    DescribeCall(const F& describe) noexcept  // NOLINT(google-explicit-constructor): used like a function argument
        : object_(&describe), call_([](const void* object) { return (*static_cast<const F*>(object))(); }) {}

    [[nodiscard]] explicit operator bool() const noexcept { return call_ != nullptr; }
    [[nodiscard]] CallDetails operator()() const { return call_ != nullptr ? call_(object_) : CallDetails{}; }

private:
    const void* object_ = nullptr;
    CallDetails (*call_)(const void*) = nullptr;
};

// Why a sandbox was suspended (D5).
enum class SuspendCause : std::uint8_t {
    errors,  // Limits::max_errors script errors
    budget,  // instruction budget exceeded (at once)
    memory,  // memory cap exceeded (at once)
    saved,   // restored from a save (Sandbox::suspend)
};

[[nodiscard]] std::string_view to_string(SuspendCause cause) noexcept;

// NOLINTBEGIN(readability-redundant-member-init)
// A suspension as the host reports it to the player (message box).
struct ModSuspension {
    std::string mod{};
    std::string version{};
    Context context = Context::sim;
    SuspendCause cause = SuspendCause::errors;
    std::string hook{};     // the call that caused it
    std::string message{};  // its error message (budget/memory: which limit)
    std::string date{};     // game date of that call ("" if the call had none)
    int errors = 0;         // script errors counted until then
    bool operator==(const ModSuspension&) const = default;
};
// NOLINTEND(readability-redundant-member-init)

class Sandbox {
public:
    // Creates the state and installs the sandboxed library. Throws std::runtime_error if the state cannot be set up
    // (e.g. a memory cap too small for the standard library).
    explicit Sandbox(SandboxConfig config);
    Sandbox(const Sandbox&) = delete;
    Sandbox& operator=(const Sandbox&) = delete;
    Sandbox(Sandbox&&) = delete;
    Sandbox& operator=(Sandbox&&) = delete;
    ~Sandbox();

    // Compiles `text` (text chunks only) under the name `chunk_name` and runs it with the budget of one call.
    CallResult run(std::string_view chunk_name, std::string_view text);
    // Calls the global function `function`. `args` may push arguments, `results` reads all returned values.
    CallResult call(std::string_view function, const PushArgs& args = {}, const ReadResults& results = {});
    // Runs `block` protected and with a fresh budget, under the name `hook` in logs; for host code that touches the
    // state after setup (Lua errors and std::exceptions inside become an `error` outcome). `describe` gives the
    // arguments and game date for the error record if the call fails.
    CallResult protect(std::string_view hook, const HostBlock& block, DescribeCall describe = {});

    [[nodiscard]] const std::string& mod_id() const noexcept;
    [[nodiscard]] Context context() const noexcept;
    [[nodiscard]] const Limits& limits() const noexcept;
    [[nodiscard]] bool suspended() const noexcept;
    // Why the sandbox was suspended (empty while it is not).
    [[nodiscard]] const std::string& suspend_reason() const noexcept;
    // Suspends the sandbox now (a save recorded the suspension, D5): every later call returns `suspended`. Not
    // reported by take_suspension() (the player was told when it happened).
    void suspend(std::string reason);
    // The suspension that happened in a call since the last take (at most once per sandbox), for the message box.
    [[nodiscard]] std::optional<ModSuspension> take_suspension();
    // Script errors counted towards Limits::max_errors.
    [[nodiscard]] int error_count() const noexcept;
    // Restores the count from a save, so a reloaded game suspends the mod at the same error as the uninterrupted
    // run (D5). Clamped to 0..max_errors; it never suspends by itself (a full count suspends at the next error).
    void set_error_count(int errors) noexcept;
    // The mod's log module "mods.<id>" (its print/oa4.log output, its errors, its suspension).
    [[nodiscard]] log::Module& log_module() const noexcept;
    // Bytes currently allocated by this state (counted by the allocator).
    [[nodiscard]] std::size_t memory_used() const noexcept;

    // The raw state for binding host functions during setup (e.g. through sol2, see oa4/scripting/sol.hpp). Host
    // code must not run Lua code on it outside call()/run()/protect(): only those apply the budget.
    [[nodiscard]] lua_State* lua() const noexcept;

    struct Impl;

private:
    std::unique_ptr<Impl> impl_;
};

}  // namespace oa4::scripting
