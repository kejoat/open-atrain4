#pragma once
// Internals shared by log.cpp, scopes.cpp and the crash handler. Everything here that is marked "crash-safe" uses
// no heap and no blocking locks, so it can run inside a signal handler or an SEH filter (best effort).

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace oa4::log::internal {

// Unbuffered text sink used by the crash path (a raw file handle writer).
struct RawOut {
    void* context = nullptr;
    void (*function)(void* context, std::string_view text) noexcept = nullptr;
    void operator()(std::string_view text) const noexcept { function(context, text); }
};

// Decimal / "0x..." hex text of a number in a caller-provided buffer (crash-safe).
using NumberBuffer = std::array<char, 24>;
std::string_view to_dec(std::uint64_t value, NumberBuffer& buffer) noexcept;
std::string_view to_hex(std::uint64_t value, NumberBuffer& buffer) noexcept;

// OS thread id without thread_local caching (crash-safe).
std::uint64_t os_thread_id() noexcept;

// Writes the scope stacks of all registered threads, the calling thread first (crash-safe; other threads' stacks
// are read while they may still run, so their entries can be torn in rare cases).
void write_all_scopes(const RawOut& out) noexcept;

// Writes the ring buffer lines, oldest first, one per line (crash-safe: tries the lock briefly, then reads anyway).
// Returns the number of lines written.
std::size_t write_recent_lines(const RawOut& out) noexcept;

}  // namespace oa4::log::internal
