#pragma once
// Internal state of a Sandbox, shared by sandbox.cpp (state, allocator, budget, calls) and library.cpp (the
// sandboxed standard library). The Lua state's extra space holds a pointer to it, so C functions find it from any
// thread (coroutine) of the state.

#include <lua.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

#include "oa4/core/log.hpp"
#include "oa4/scripting/sandbox.hpp"

namespace oa4::scripting {

enum class Abort : std::uint8_t { none, budget, memory };

struct Sandbox::Impl {
    SandboxConfig config;
    lua_State* lua = nullptr;

    // Allocator accounting (allocate()).
    std::size_t used = 0;
    // A refused allocation is only final if Lua's retry after its emergency GC is refused too; the first refusal
    // is remembered here until that retry decides.
    bool memory_refusal_pending = false;
    void* refused_ptr = nullptr;
    std::size_t refused_old = 0;
    std::size_t refused_new = 0;
    // Strings: header bytes of a string object in this Lua build (measured at setup), the size of the last string
    // allocation (for that measurement) and the length of a string refused for being longer than max_string.
    std::size_t string_header = 0;
    std::size_t last_string_bytes = 0;
    std::size_t refused_string = 0;

    // Budget of the running call (count_hook(), charge()).
    std::uint64_t executed = 0;
    Abort abort = Abort::none;
    int abort_message_ref = LUA_NOREF;  // registry: preallocated error string, raised without allocating

    // Error policy (D5).
    int errors = 0;
    bool suspended = false;
    std::string suspend_reason;
    std::optional<ModSuspension> new_suspension;  // happened in a call, not yet taken by the host
    log::Module* mod_log = nullptr;               // "mods.<id>"
    std::string traceback;                        // filled by the message handler of the running call
};

// The Impl of the state `lua` belongs to (any thread of it).
[[nodiscard]] Sandbox::Impl& impl_of(lua_State* lua) noexcept;

// Installs the sandboxed library into the state (called once, protected, by the Sandbox constructor).
void open_sandbox_library(lua_State* lua, Sandbox::Impl& impl);

// Adds `amount` to the running call's instruction count (for C functions whose work is not visible to the count
// hook) and raises the uncatchable budget abort if the budget is used up.
void charge(lua_State* lua, std::uint64_t amount);

// Bytes that cost one instruction when C code copies or scans them (string results, utf8 scans, string.rep).
inline constexpr std::uint64_t kBytesPerInstruction = 16;
// Strings from this length on are charged when they are created. Shorter ones are free (at most 64 instructions' worth
// of copying per new string): host libraries create strings whose length depends on the compiler (sol2's metatable
// names hold demangled type names, with Clang even the source path), and charging those changed the instruction count
// between Windows/GCC and Clang (determinism.expected); long-string compares use the same threshold.
inline constexpr std::size_t kChargedStringBytes = 1024;

inline void charge_bytes(lua_State* lua, std::uint64_t bytes) {
    charge(lua, bytes / kBytesPerInstruction);
}

}  // namespace oa4::scripting
