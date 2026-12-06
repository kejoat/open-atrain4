#include "oa4/scripting/sandbox.hpp"

#include <lauxlib.h>
#include <lua.h>
#include <oa4_lua.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <format>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include "oa4/core/log.hpp"
#include "oa4/scripting/mod_errors.hpp"
#include "sandbox_impl.hpp"

namespace oa4::scripting {

namespace {

// Extra room above the cap once a memory abort is final, so the error can unwind and a traceback can be built.
constexpr std::size_t kUnwindReserve = std::size_t{1024} * 1024;
// The message every abort raises inside Lua; the host reports the real reason (budget or memory).
constexpr const char* kAbortMessage = "mod script aborted by the sandbox";
// Longest error message kept from a script (error(string.rep("x", 1e7)) must not reach logs, saves and windows).
constexpr std::size_t kMaxErrorText = 1024;

// lua_Alloc with a per-state cap (design 4.4). Lua runs an emergency full GC after a refused allocation and asks
// again; only a refused retry (or a refusal Lua cannot retry) is a memory abort, so garbage near the cap is fine.
void* allocate(void* user, void* ptr, std::size_t old_size, std::size_t new_size) noexcept {
    auto& impl = *static_cast<Sandbox::Impl*>(user);
    const std::size_t old_bytes = ptr != nullptr ? old_size : 0;  // without a block, old_size is a type tag
    if (new_size == 0) {
        std::free(ptr);  // NOLINT(*-no-malloc,*-owning-memory): Lua's allocator contract is malloc-style
        impl.used -= old_bytes;
        return nullptr;
    }
    const bool is_retry = impl.memory_refusal_pending && ptr == impl.refused_ptr && old_size == impl.refused_old &&
                          new_size == impl.refused_new;
    // A new string object (old_size is then its type tag). Strings are capped by length (max_string), so no single
    // VM instruction or C function copies, compares or scans more than that, and long ones are charged below.
    const bool new_string = ptr == nullptr && old_size == LUA_TSTRING;
    std::size_t string_length = 0;
    if (new_string) {
        impl.last_string_bytes = new_size;
        string_length = new_size > impl.string_header + 1 ? new_size - impl.string_header - 1 : 0;
    }
    const bool too_long = new_string && string_length > impl.config.limits.max_string;
    if (too_long || new_size > old_bytes) {
        const bool final_abort = impl.abort == Abort::memory && !impl.memory_refusal_pending;
        const std::size_t limit = impl.config.limits.memory_cap + (final_abort ? kUnwindReserve : 0);
        const std::size_t grow = new_size > old_bytes ? new_size - old_bytes : 0;
        if (too_long || impl.used > limit || grow > limit - impl.used) {
            if (too_long && impl.abort == Abort::none) {
                impl.refused_string = string_length;
            }
            if (is_retry) {
                impl.memory_refusal_pending = false;  // the emergency GC did not help: final
            } else if (impl.abort == Abort::none) {
                impl.abort = Abort::memory;
                impl.memory_refusal_pending = true;
                impl.refused_ptr = ptr;
                impl.refused_old = old_size;
                impl.refused_new = new_size;
            }
            return nullptr;
        }
    }
    void* block = std::realloc(ptr, new_size);  // NOLINT(*-no-malloc,*-owning-memory)
    if (block == nullptr) {
        return nullptr;  // the system is out of memory: Lua raises a memory error, reported as such
    }
    impl.used = impl.used - old_bytes + new_size;
    if (new_string && string_length >= kChargedStringBytes) {
        // Filling the string (concatenation, string.sub/upper/format/..., print) is work the count hook cannot see.
        // The allocator cannot raise: the next count-hook check ends the call if this used up the budget.
        const std::uint64_t cost = string_length / kBytesPerInstruction;
        impl.executed += std::min(cost, std::numeric_limits<std::uint64_t>::max() - impl.executed);
    }
    if (impl.memory_refusal_pending) {
        // The retry worked: the GC freed enough, no abort. Any other successful allocation means Lua gave up on the
        // refused one and raised a memory error: the abort stands.
        if (is_retry) {
            impl.abort = Abort::none;
        }
        impl.memory_refusal_pending = false;
    }
    return block;
}

void count_hook(lua_State* lua, lua_Debug* debug);

[[noreturn]] void raise_abort(lua_State* lua, Sandbox::Impl& impl) {
    // Re-armed to fire on every instruction: a pcall in the script that catches the abort runs at most one more
    // instruction before the next abort, so the error always unwinds to the host.
    lua_sethook(lua, count_hook, LUA_MASKCOUNT, 1);
    oa4_lua_allow_hooks(lua);  // else an xpcall handler would run hook-free (and unbudgeted) during the unwind
    impl.memory_refusal_pending = false;
    lua_rawgeti(lua, LUA_REGISTRYINDEX, impl.abort_message_ref);  // no allocation
    lua_error(lua);
    std::abort();  // not reached: lua_error does not return
}

void count_hook(lua_State* lua, lua_Debug* /*debug*/) {
    auto& impl = impl_of(lua);
    if (impl.abort == Abort::none) {
        impl.executed += kHookInterval;
        if (impl.executed <= impl.config.limits.instruction_budget) {
            return;
        }
        impl.abort = Abort::budget;
    }
    raise_abort(lua, impl);
}

// Message handler of the host's protected call: records the traceback, keeps the error object.
int message_handler(lua_State* lua) {
    auto& impl = impl_of(lua);
    impl.memory_refusal_pending = false;  // an error is being raised: a pending refusal is final
    luaL_traceback(lua, lua, nullptr, 1);
    std::size_t length = 0;
    const char* text = lua_tolstring(lua, -1, &length);
    try {
        impl.traceback.assign(text != nullptr ? text : "", length);
    } catch (const std::exception&) {
        impl.traceback.clear();
    }
    lua_pop(lua, 1);
    return 1;
}

// Runs the HostBlock passed as light userdata. std::exceptions become Lua errors; Lua's own errors (C++ exceptions
// of another type, Lua is compiled as C++) pass through.
int run_host_block(lua_State* lua) {
    const auto* block = static_cast<const HostBlock*>(lua_touserdata(lua, 1));
    lua_settop(lua, 0);
    std::array<char, 512> message{};
    try {
        (*block)(lua);
        return 0;
    } catch (const std::exception& error) {
        const std::string_view what = error.what();
        const std::size_t length = std::min(what.size(), message.size() - 1);
        std::memcpy(message.data(), what.data(), length);
    }
    return luaL_error(lua, "%s", message.data());
}

// Error object as text without metamethods or allocation (the state may be out of memory here).
std::string error_text(lua_State* lua, int index) {
    switch (lua_type(lua, index)) {
        case LUA_TSTRING: {
            std::size_t length = 0;
            const char* text = lua_tolstring(lua, index, &length);
            // Control characters escaped: the message goes to the log, the suspension reason and the save.
            return log::untrusted(std::string_view(text, length), kMaxErrorText);
        }
        case LUA_TNUMBER:
            if (lua_isinteger(lua, index) != 0) {
                return std::format("{}", lua_tointeger(lua, index));
            }
            return std::format("{}", lua_tonumber(lua, index));
        default:
            return std::format("(error object is a {} value)", lua_typename(lua, lua_type(lua, index)));
    }
}

}  // namespace

Sandbox::Impl& impl_of(lua_State* lua) noexcept {
    return **static_cast<Sandbox::Impl**>(lua_getextraspace(lua));
}

void charge(lua_State* lua, std::uint64_t amount) {
    auto& impl = impl_of(lua);
    if (impl.abort == Abort::none) {
        const std::uint64_t room = std::numeric_limits<std::uint64_t>::max() - impl.executed;
        impl.executed += std::min(amount, room);
        if (impl.executed <= impl.config.limits.instruction_budget) {
            return;
        }
        impl.abort = Abort::budget;
    }
    raise_abort(lua, impl);
}

namespace {

// Steps of the patched pattern matcher (oa4_lua.h): charged like VM instructions, so backtracking patterns and long
// scans end in a budget abort instead of hanging the game. Plain states (tests, tools) are left alone.
void match_steps(lua_State* lua, std::size_t steps) {
    void* user = nullptr;
    if (lua_getallocf(lua, &user) != allocate) {
        return;
    }
    charge(lua, steps);
}

// The sandbox whose call runs on this thread (compare_bytes has no lua_State to find it).
thread_local Sandbox::Impl* running_call = nullptr;

// Bytes of long-string compares ('==', '<', table keys; oa4_lua.h): one VM instruction can compare two 1 MiB strings.
// Counted like string creation in the allocator, from the same length on: shorter compares include sol2's registry
// lookups by type name, whose length depends on the compiler. The next count-hook check raises the abort (no raise
// here).
void compare_bytes(std::size_t bytes) {
    Sandbox::Impl* impl = running_call;
    if (impl == nullptr || bytes < kChargedStringBytes) {
        return;
    }
    const std::uint64_t cost = bytes / kBytesPerInstruction;
    impl->executed += std::min(cost, std::numeric_limits<std::uint64_t>::max() - impl->executed);
}

}  // namespace

std::string_view to_string(Context context) noexcept {
    switch (context) {
        case Context::sim:
            return "sim";
        case Context::ui:
            return "ui";
    }
    return "?";
}

std::string_view to_string(SuspendCause cause) noexcept {
    switch (cause) {
        case SuspendCause::errors:
            return "script errors";
        case SuspendCause::budget:
            return "instruction budget exceeded";
        case SuspendCause::memory:
            return "memory cap exceeded";
        case SuspendCause::saved:
            return "suspended in the save";
    }
    return "?";
}

std::string_view to_string(Outcome outcome) noexcept {
    switch (outcome) {
        case Outcome::ok:
            return "ok";
        case Outcome::error:
            return "error";
        case Outcome::budget_exceeded:
            return "instruction budget exceeded";
        case Outcome::memory_exceeded:
            return "memory cap exceeded";
        case Outcome::suspended:
            return "suspended";
    }
    return "?";
}

namespace {

void close_state(lua_State* lua) noexcept {
    if (lua != nullptr) {
        lua_close(lua);
    }
}

int throw_on_panic(lua_State* lua) {
    // Only reachable if host code calls a raising API function outside call()/run()/protect().
    throw std::runtime_error("Lua panic (unprotected error): " + error_text(lua, -1));
}

// Ends a protected call: classifies the status, applies the error policy (D5) and logs the error record.
CallResult finish_call(Sandbox::Impl& impl, std::string_view hook, int status, int base, const DescribeCall& describe) {
    CallResult result;
    result.instructions = impl.executed;
    if (impl.abort != Abort::none || status == LUA_ERRMEM) {
        const bool budget = impl.abort == Abort::budget;
        result.outcome = budget ? Outcome::budget_exceeded : Outcome::memory_exceeded;
        if (budget) {
            result.message = std::format("instruction budget of {} exceeded", impl.config.limits.instruction_budget);
        } else if (impl.refused_string != 0) {
            result.message = std::format("a string of {} bytes was refused: at most {} bytes per string",
                                         impl.refused_string, impl.config.limits.max_string);
        } else {
            result.message = std::format("memory cap of {} bytes exceeded", impl.config.limits.memory_cap);
        }
        result.traceback = impl.traceback;
    } else if (status != LUA_OK) {
        result.outcome = Outcome::error;
        result.message = error_text(impl.lua, -1);
        result.traceback = impl.traceback;
    }
    lua_settop(impl.lua, base);
    impl.abort = Abort::none;
    impl.memory_refusal_pending = false;
    impl.refused_string = 0;
    lua_sethook(impl.lua, count_hook, LUA_MASKCOUNT, static_cast<int>(kHookInterval));
    const std::string_view context = to_string(impl.config.context);
    if (result.ok()) {
        OA4_LOG_TRACE("mods.lua", "mod '{}' ({}) hook '{}': ok, {} instructions, {} bytes", impl.config.mod_id, context,
                      hook, result.instructions, impl.used);
        return result;
    }

    if (result.outcome == Outcome::error) {
        ++impl.errors;
    }
    CallDetails details;
    try {
        details = describe();
    } catch (const std::exception& e) {  // the record is still written, without the details
        details.args = std::format("(cannot describe the call: {})", e.what());
    }
    OA4_LOG_TO(log::Level::error, *impl.mod_log, "{}",
               format_mod_error({.mod = impl.config.mod_id,
                                 .version = impl.config.version,
                                 .context = impl.config.context,
                                 .hook = hook,
                                 .outcome = result.outcome,
                                 .message = result.message,
                                 .traceback = result.traceback,
                                 .details = details,
                                 .errors = impl.errors,
                                 .max_errors = impl.config.limits.max_errors,
                                 .instructions = result.instructions,
                                 .budget = impl.config.limits.instruction_budget,
                                 .memory = impl.used,
                                 .memory_cap = impl.config.limits.memory_cap}));
    SuspendCause cause = SuspendCause::errors;
    if (result.outcome == Outcome::error) {
        if (impl.errors >= impl.config.limits.max_errors) {
            impl.suspend_reason = std::format("{} script errors; last in '{}': {}", impl.errors, hook, result.message);
        }
    } else {
        cause = result.outcome == Outcome::budget_exceeded ? SuspendCause::budget : SuspendCause::memory;
        impl.suspend_reason = std::format("{} in '{}'", to_string(result.outcome), hook);
    }
    if (!impl.suspend_reason.empty()) {
        impl.suspended = true;
        impl.new_suspension = ModSuspension{.mod = impl.config.mod_id,
                                            .version = impl.config.version,
                                            .context = impl.config.context,
                                            .cause = cause,
                                            .hook = std::string(hook),
                                            .message = result.message,
                                            .date = details.date,
                                            .errors = impl.errors};
        OA4_LOG_TO(log::Level::error, *impl.mod_log,
                   "mod '{}' {} ({}) suspended for the rest of the game{}: {}; its hooks are skipped (D5)",
                   impl.config.mod_id, impl.config.version, context,
                   details.date.empty() ? std::string{} : " at " + details.date, impl.suspend_reason);
    }
    return result;
}

CallResult protected_run(Sandbox::Impl& impl, std::string_view hook, const HostBlock& block,
                         const DescribeCall& describe = {}) {
    if (impl.suspended) {
        return {.outcome = Outcome::suspended, .message = impl.suspend_reason};
    }
    // Breadcrumb: a crash inside the call names the mod and the hook in the crash report (ADR 0003).
    OA4_LOG_SCOPE("mod_hook", "mod={} {} context={} hook={}", impl.config.mod_id, impl.config.version,
                  to_string(impl.config.context), hook);
    lua_State* lua = impl.lua;
    impl.executed = 0;
    impl.abort = Abort::none;
    impl.refused_string = 0;
    impl.traceback.clear();
    lua_sethook(lua, count_hook, LUA_MASKCOUNT, static_cast<int>(kHookInterval));  // also resets the count
    const int base = lua_gettop(lua);
    lua_pushcfunction(lua, message_handler);
    lua_pushcfunction(lua, run_host_block);
    lua_pushlightuserdata(lua, const_cast<HostBlock*>(&block));  // NOLINT(*-const-cast): read back as const
    Sandbox::Impl* const outer = std::exchange(running_call, &impl);
    const int status = lua_pcall(lua, 1, 0, base + 1);
    running_call = outer;
    return finish_call(impl, hook, status, base, describe);
}

}  // namespace

Sandbox::Sandbox(SandboxConfig config) : impl_(std::make_unique<Impl>()) {
    Impl& impl = *impl_;
    impl.config = std::move(config);
    impl.mod_log = &mod_log(impl.config.mod_id);
    OA4_LOG_SCOPE("Sandbox::Sandbox", "mod={} context={}", impl.config.mod_id, to_string(impl.config.context));
    [[maybe_unused]] static const bool kStepsInstalled = [] {
        oa4_lua_set_step_function(match_steps);
        oa4_lua_set_compare_function(compare_bytes);
        return true;
    }();
    impl.lua = oa4_lua_newstate(allocate, &impl);
    if (impl.lua == nullptr) {
        throw std::runtime_error(std::format("mod '{}': cannot create a Lua state (memory cap {} bytes)",
                                             impl.config.mod_id, impl.config.limits.memory_cap));
    }
    *static_cast<Impl**>(lua_getextraspace(impl.lua)) = &impl;  // copied into every new thread (coroutine)
    lua_atpanic(impl.lua, throw_on_panic);
    oa4_lua_disable_weak_tables(impl.lua);

    const HostBlock setup = [&impl](lua_State* lua) {
        // The header size of a string object in this Lua build, so the allocator caps and charges strings by their
        // exact length (the same on every platform). 100 bytes: a long string, always a new object.
        constexpr std::size_t kProbe = 100;
        const std::array<char, kProbe> probe{};
        lua_pushlstring(lua, probe.data(), probe.size());
        impl.string_header = impl.last_string_bytes - kProbe - 1;
        lua_pop(lua, 1);
        lua_pushstring(lua, kAbortMessage);
        impl.abort_message_ref = luaL_ref(lua, LUA_REGISTRYINDEX);
        open_sandbox_library(lua, impl);
    };
    const CallResult result = protected_run(impl, "<setup>", setup);
    if (!result.ok()) {
        close_state(impl.lua);
        impl.lua = nullptr;
        throw std::runtime_error(std::format("mod '{}': cannot set up the Lua sandbox: {}: {}", impl.config.mod_id,
                                             to_string(result.outcome), result.message));
    }
    OA4_LOG_DEBUG("mods.lua", "mod '{}' ({}): sandbox ready, {} bytes, budget {} instructions, cap {} bytes",
                  impl.config.mod_id, to_string(impl.config.context), impl.used, impl.config.limits.instruction_budget,
                  impl.config.limits.memory_cap);
}

Sandbox::~Sandbox() {
    close_state(impl_->lua);
}

CallResult Sandbox::run(std::string_view chunk_name, std::string_view text) {
    const HostBlock block = [chunk_name, text](lua_State* lua) {
        const std::string name = "=" + std::string(chunk_name);
        if (luaL_loadbufferx(lua, text.data(), text.size(), name.c_str(), "t") != LUA_OK) {
            lua_error(lua);
        }
        lua_call(lua, 0, 0);
    };
    return protected_run(*impl_, chunk_name, block);
}

CallResult Sandbox::call(std::string_view function, const PushArgs& args, const ReadResults& results) {
    const HostBlock block = [function, &args, &results](lua_State* lua) {
        const std::string name(function);
        if (lua_getglobal(lua, name.c_str()) != LUA_TFUNCTION) {
            luaL_error(lua, "the mod has no function '%s'", name.c_str());
        }
        const int pushed = args ? args(lua) : 0;
        lua_call(lua, pushed, LUA_MULTRET);
        if (results) {
            results(lua, 1, lua_gettop(lua));
        }
    };
    return protected_run(*impl_, function, block);
}

CallResult Sandbox::protect(std::string_view hook, const HostBlock& block, DescribeCall describe) {
    return protected_run(*impl_, hook, block, describe);
}

const std::string& Sandbox::mod_id() const noexcept {
    return impl_->config.mod_id;
}
Context Sandbox::context() const noexcept {
    return impl_->config.context;
}
const Limits& Sandbox::limits() const noexcept {
    return impl_->config.limits;
}
bool Sandbox::suspended() const noexcept {
    return impl_->suspended;
}
const std::string& Sandbox::suspend_reason() const noexcept {
    return impl_->suspend_reason;
}
void Sandbox::suspend(std::string reason) {
    impl_->suspend_reason = reason.empty() ? std::string{"suspended"} : std::move(reason);
    impl_->suspended = true;
    OA4_LOG_TO(log::Level::info, *impl_->mod_log, "mod '{}' {} ({}) stays suspended (recorded in the save): {}",
               impl_->config.mod_id, impl_->config.version, to_string(impl_->config.context), impl_->suspend_reason);
}
std::optional<ModSuspension> Sandbox::take_suspension() {
    return std::exchange(impl_->new_suspension, std::nullopt);
}
int Sandbox::error_count() const noexcept {
    return impl_->errors;
}
void Sandbox::set_error_count(int errors) noexcept {
    impl_->errors = std::clamp(errors, 0, std::max(impl_->config.limits.max_errors, 0));
}
log::Module& Sandbox::log_module() const noexcept {
    return *impl_->mod_log;
}
std::size_t Sandbox::memory_used() const noexcept {
    return impl_->used;
}
lua_State* Sandbox::lua() const noexcept {
    return impl_->lua;
}

}  // namespace oa4::scripting
