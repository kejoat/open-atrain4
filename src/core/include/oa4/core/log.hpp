#pragma once
// Logging for all OpenA4 modules (ADR 0003). Thin layer over spdlog; no other module includes spdlog.
//
//   OA4_LOG_INFO("sim", "cash {} -> {}", old_cash, new_cash);
//   OA4_LOG_SCOPE("LoadMap", "file={} slot={}", file, slot);   // breadcrumb for crash reports
//
// Every line carries UTC time, level, module, OS thread id, function and file:line. Module names must be string
// literals (each call site caches its module handle). Levels are per module and changeable at runtime with a spec
// string such as "info,sim=trace,render=warn" (set_levels(), Config::levels, env var OPENA4_LOG).

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <optional>
#include <source_location>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace oa4::log {

enum class Level : std::uint8_t { trace, debug, info, warn, error, fatal, off };

// "trace", "debug", "info", "warn" ("warning"), "error", "fatal" ("critical"), "off"; case-insensitive.
[[nodiscard]] std::optional<Level> parse_level(std::string_view text) noexcept;
// Upper-case name used in log lines ("TRACE" ... "FATAL", "OFF").
[[nodiscard]] std::string_view to_string(Level level) noexcept;

// Parsed form of "info,sim=trace,render=warn": an optional default level plus per-module overrides.
// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct LevelSpec {
    std::optional<Level> default_level{};
    std::vector<std::pair<std::string, Level>> modules{};
};
// NOLINTEND(readability-redundant-member-init)
// Returns nullopt on a syntax error and, if `error` is given, a message naming the bad token and the whole spec.
[[nodiscard]] std::optional<LevelSpec> parse_level_spec(std::string_view text, std::string* error = nullptr);

// Default level of this build: INFO for release builds (NDEBUG), DEBUG otherwise.
[[nodiscard]] Level build_default_level() noexcept;

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct Config {
    std::string default_levels{};  // applied before OPENA4_LOG, which overrides it (a tool's own default)
    std::string levels{};          // level spec, applied after OPENA4_LOG (so it wins)
    std::filesystem::path file{};  // rotating log file; empty = no file
    std::size_t max_file_bytes = std::size_t{5} * 1024 * 1024;
    std::size_t max_files = 3;          // rotated files kept besides the current one
    bool console = false;               // colored output on stderr
    std::size_t recent_capacity = 256;  // in-memory ring of the last N lines (for crash reports)
    Level recent_level = Level::debug;  // ring records from this level, regardless of module levels
    bool read_env = true;               // apply the OPENA4_LOG environment variable
};
// NOLINTEND(readability-redundant-member-init)

// (Re)initialises sinks, levels and the ring buffer. Logging before init() goes to the ring buffer only. Returns
// false (and logs an ERROR with the reason) if the log file cannot be opened or a level spec is invalid; the other
// sinks are still set up.
bool init(const Config& config, std::string* error = nullptr);
// Flushes and removes all sinks (the ring buffer keeps working).
void shutdown() noexcept;
void flush() noexcept;

// Merges a spec into the current levels: a bare level sets the default, "module=level" a module override. Invalid
// specs change nothing and return false.
bool set_levels(std::string_view spec, std::string* error = nullptr);
// Effective sink level of a module (override or default).
[[nodiscard]] Level level(std::string_view module);

// Current log file and its rotated siblings (for support bundles); empty without a file sink.
[[nodiscard]] std::vector<std::filesystem::path> log_files();
// The last lines of the ring buffer, oldest first.
[[nodiscard]] std::vector<std::string> recent_lines();

// Per-module logger handle. Obtain with module(); handles live until program exit.
class Module {
public:
    explicit Module(std::string name) : name_(std::move(name)) {}
    Module(const Module&) = delete;
    Module& operator=(const Module&) = delete;
    Module(Module&&) = delete;
    Module& operator=(Module&&) = delete;
    ~Module() = default;

    [[nodiscard]] std::string_view name() const noexcept { return name_; }
    // Cheap pre-check before any formatting happens.
    [[nodiscard]] bool enabled(Level lvl) const noexcept { return lvl >= gate_.load(std::memory_order_relaxed); }

private:
    friend struct ModuleAccess;
    std::string name_;
    std::atomic<Level> level_{Level::info};  // sink level
    std::atomic<Level> gate_{Level::trace};  // min(sink level, ring level)
};

// Returns the handle for a module name, creating it on first use (thread-safe).
[[nodiscard]] Module& module(std::string_view name);

// One active OA4_LOG_SCOPE as reported by current_scopes().
// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct ScopeInfo {
    std::string name{};
    std::string function{};
    std::string file{};
    std::uint32_t line = 0;
    std::string values{};
};
// NOLINTEND(readability-redundant-member-init)
// Active scopes of the calling thread, outermost first.
[[nodiscard]] std::vector<ScopeInfo> current_scopes();

// OS thread id as shown in log lines ("t1234").
[[nodiscard]] std::uint64_t thread_id() noexcept;

// UTF-8 text of a path for log messages (std::format cannot format paths in C++20).
[[nodiscard]] std::string path_str(const std::filesystem::path& path);

// Text from an untrusted source (mod scripts, mod files, foreign saves) made safe for one log line: control
// characters (except tab) as \xNN, so it cannot forge further lines or terminal escapes; cut after `max_bytes` (at a
// UTF-8 boundary) with "...(<n> bytes)".
[[nodiscard]] std::string untrusted(std::string_view text, std::size_t max_bytes = 1024);

namespace detail {

void emit(Module& mod, Level lvl, const std::source_location& loc, std::string_view fmt,
          std::format_args args) noexcept;

template <class... Args>
void write(Module& mod, Level lvl, const std::source_location& loc, std::format_string<Args...> fmt,
           Args&&... args) noexcept {
    emit(mod, lvl, loc, fmt.get(), std::make_format_args(args...));
}

// "void oa4::ns::Foo::bar(int) const" -> "oa4::ns::Foo::bar" (no allocation).
[[nodiscard]] std::string_view short_function_name(std::string_view pretty) noexcept;
// Source path relative to the repository root when it lies inside it (no allocation).
[[nodiscard]] std::string_view relative_source_path(std::string_view path) noexcept;

inline constexpr std::size_t kScopeValueChars = 192;
inline constexpr std::size_t kMaxScopeDepth = 32;

// Fixed-size scope slot: values are formatted into the inline buffer, so crash reports need no heap.
struct ScopeEntry {
    const char* name = nullptr;
    const char* function = nullptr;
    const char* file = nullptr;
    std::uint32_t line = 0;
    std::array<char, kScopeValueChars> values{};
};

ScopeEntry* push_scope(const char* name, const std::source_location& loc) noexcept;  // nullptr if stack is full
void pop_scope() noexcept;
void set_scope_values(ScopeEntry& entry, std::string_view fmt, std::format_args args) noexcept;

}  // namespace detail

// RAII breadcrumb; use through OA4_LOG_SCOPE only (must be a local variable, destroyed in LIFO order).
class Scope {
public:
    // Names are char arrays (string literals): the stack keeps only the pointer.
    template <std::size_t N>
    Scope(const std::source_location& loc, const char (&name)[N]) noexcept  // NOLINT(*-avoid-c-arrays)
        : entry_(detail::push_scope(name, loc)) {}
    template <std::size_t N, class... Args>
    Scope(const std::source_location& loc, const char (&name)[N],  // NOLINT(*-avoid-c-arrays)
          std::format_string<Args...> fmt, Args&&... args) noexcept
        : entry_(detail::push_scope(name, loc)) {
        if (entry_ != nullptr) {
            detail::set_scope_values(*entry_, fmt.get(), std::make_format_args(args...));
        }
    }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
    Scope(Scope&&) = delete;
    Scope& operator=(Scope&&) = delete;
    ~Scope() { detail::pop_scope(); }

private:
    detail::ScopeEntry* entry_;
};

}  // namespace oa4::log

#define OA4_LOG_CONCAT_INNER(a, b) a##b
#define OA4_LOG_CONCAT(a, b) OA4_LOG_CONCAT_INNER(a, b)

// OA4_LOG(level, "module", "format {}", args...). The "" prefix rejects non-literal module names at compile time.
#define OA4_LOG(lvl, module_name, ...)                                                                     \
    do {                                                                                                   \
        static ::oa4::log::Module& oa4_log_module_ = ::oa4::log::module("" module_name);                   \
        if (oa4_log_module_.enabled(lvl)) {                                                                \
            ::oa4::log::detail::write(oa4_log_module_, lvl, std::source_location::current(), __VA_ARGS__); \
        }                                                                                                  \
    } while (false)

// OA4_LOG_TO(level, handle, "format {}", args...) for module names known only at run time (e.g. "mods.<id>", one per
// mod): `handle` is a Module& obtained once with oa4::log::module().
#define OA4_LOG_TO(lvl, module_handle, ...)                                                                \
    do {                                                                                                   \
        ::oa4::log::Module& oa4_log_target_ = (module_handle);                                             \
        if (oa4_log_target_.enabled(lvl)) {                                                                \
            ::oa4::log::detail::write(oa4_log_target_, lvl, std::source_location::current(), __VA_ARGS__); \
        }                                                                                                  \
    } while (false)

#define OA4_LOG_TRACE(module_name, ...) OA4_LOG(::oa4::log::Level::trace, module_name, __VA_ARGS__)
#define OA4_LOG_DEBUG(module_name, ...) OA4_LOG(::oa4::log::Level::debug, module_name, __VA_ARGS__)
#define OA4_LOG_INFO(module_name, ...) OA4_LOG(::oa4::log::Level::info, module_name, __VA_ARGS__)
#define OA4_LOG_WARN(module_name, ...) OA4_LOG(::oa4::log::Level::warn, module_name, __VA_ARGS__)
#define OA4_LOG_ERROR(module_name, ...) OA4_LOG(::oa4::log::Level::error, module_name, __VA_ARGS__)
// FATAL logs and flushes; it does not terminate (the caller decides, e.g. oa4::crash::write_report + exit).
#define OA4_LOG_FATAL(module_name, ...) OA4_LOG(::oa4::log::Level::fatal, module_name, __VA_ARGS__)

// OA4_LOG_SCOPE("Name") or OA4_LOG_SCOPE("Name", "key={} other={}", a, b). Name must be a string literal.
#define OA4_LOG_SCOPE(...)                                             \
    const ::oa4::log::Scope OA4_LOG_CONCAT(oa4_log_scope_, __LINE__) { \
        std::source_location::current(), __VA_ARGS__                   \
    }
