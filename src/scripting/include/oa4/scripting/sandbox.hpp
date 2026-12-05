#pragma once
// Lua 5.4 sandbox for mod scripts (design docs/design/mod-api.md section 4, decisions D1, D5, D9).
//
// One Sandbox = one lua_State for one mod in one context (sim or ui). It owns the allowed standard library, the
// mod-local text-only require(), the per-call instruction budget and the memory cap. Every call into Lua goes through
// call()/run(), which run protected, classify the outcome and apply the error policy: after `max_errors` errors, or
// at once on a budget or memory abort, the sandbox is suspended and refuses further calls.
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

struct lua_State;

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
};

// Returns the text of a file of the same mod package (path relative to the package root, '/' separated, e.g.
// "scripts/util.lua"), or nullopt if there is no such file.
using ScriptSource = std::function<std::optional<std::string>(std::string_view path)>;
// Receives the text of print() calls; the default writes it to the log at INFO.
using PrintSink = std::function<void(std::string_view text)>;

struct SandboxConfig {
    std::string mod_id{};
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
    // state after setup (Lua errors and std::exceptions inside become an `error` outcome).
    CallResult protect(std::string_view hook, const HostBlock& block);

    [[nodiscard]] const std::string& mod_id() const noexcept;
    [[nodiscard]] Context context() const noexcept;
    [[nodiscard]] const Limits& limits() const noexcept;
    [[nodiscard]] bool suspended() const noexcept;
    // Why the sandbox was suspended (empty while it is not).
    [[nodiscard]] const std::string& suspend_reason() const noexcept;
    // Suspends the sandbox now (a save recorded the suspension, D5): every later call returns `suspended`.
    void suspend(std::string reason);
    [[nodiscard]] int error_count() const noexcept;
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
