// Logging implementation: module registry and levels, line formatting, spdlog sinks, in-memory ring buffer.
#include "oa4/core/log.hpp"

#include <spdlog/logger.h>
#include <spdlog/sinks/dist_sink.h>
#include <spdlog/sinks/rotating_file_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <deque>
#include <exception>
#include <iterator>
#include <memory>
#include <mutex>
#include <system_error>
#include <thread>

#include "log_internal.hpp"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <pthread.h>
#else
#include <sys/syscall.h>
#include <unistd.h>
#endif

#ifndef OA4_SOURCE_ROOT
#define OA4_SOURCE_ROOT ""
#endif

namespace oa4::log {

// Grants log.cpp access to Module internals without exposing setters publicly.
struct ModuleAccess {
    static void set(Module& mod, Level sink_level, Level ring_level) noexcept {
        mod.level_.store(sink_level, std::memory_order_relaxed);
        mod.gate_.store(std::min(sink_level, ring_level), std::memory_order_relaxed);
    }
    static Level sink_level(const Module& mod) noexcept { return mod.level_.load(std::memory_order_relaxed); }
};

namespace {

constexpr std::size_t kRingLineChars = 512;  // longer lines are truncated in the ring (not in the file)

// Fixed-size slots so the crash path can read them without allocating.
class RingBuffer {
public:
    void reset(std::size_t capacity) {
        const std::scoped_lock lock{mutex_};
        slots_.assign(std::max<std::size_t>(capacity, 1), {});
        lengths_.assign(slots_.size(), 0);
        written_ = 0;
    }

    void push(std::string_view line) noexcept {
        const std::scoped_lock lock{mutex_};
        if (slots_.empty()) {
            return;
        }
        const std::size_t index = written_ % slots_.size();
        auto& slot = slots_[index];
        const std::size_t n = std::min(line.size(), slot.size());
        std::ranges::copy(line.substr(0, n), slot.begin());
        lengths_[index] = n;
        ++written_;
    }

    std::vector<std::string> lines() {
        const std::scoped_lock lock{mutex_};
        std::vector<std::string> result;
        for_each_unlocked([&](std::string_view line) { result.emplace_back(line); });
        return result;
    }

    std::size_t write_crash_safe(const internal::RawOut& out) noexcept {
        // The crashing thread may hold the lock; give other threads a moment, then read without it.
        bool locked = false;
        for (int attempt = 0; attempt < 100 && !locked; ++attempt) {
            locked = mutex_.try_lock();
            if (!locked) {
                std::this_thread::yield();
            }
        }
        std::size_t count = 0;
        for_each_unlocked([&](std::string_view line) {
            out(line);
            out("\n");
            ++count;
        });
        if (locked) {
            mutex_.unlock();
        }
        return count;
    }

private:
    template <class F>
    void for_each_unlocked(F&& visit) {
        const std::size_t capacity = slots_.size();
        if (capacity == 0) {
            return;
        }
        const std::size_t count = std::min(written_, capacity);
        for (std::size_t i = written_ - count; i < written_; ++i) {
            const std::size_t index = i % capacity;
            visit(std::string_view{slots_[index].data(), lengths_[index]});
        }
    }

    std::mutex mutex_;
    std::vector<std::array<char, kRingLineChars>> slots_;
    std::vector<std::size_t> lengths_;
    std::size_t written_ = 0;
};

struct State {
    State() : dist{std::make_shared<spdlog::sinks::dist_sink_mt>()}, logger{"oa4", dist} {
        logger.set_level(spdlog::level::trace);  // filtering happens in Module
        logger.flush_on(spdlog::level::warn);
        ring.reset(Config{}.recent_capacity);
    }

    std::mutex mutex;  // guards modules, levels and file
    std::deque<Module> modules;
    Level default_level = build_default_level();
    std::vector<std::pair<std::string, Level>> overrides;
    Level recent_level = Config{}.recent_level;
    std::filesystem::path file;
    std::size_t max_files = 0;

    std::shared_ptr<spdlog::sinks::dist_sink_mt> dist;  // thread-safe sink list, swapped by init()
    spdlog::logger logger;
    RingBuffer ring;
};

State& state() {
    static State instance;
    return instance;
}

Level effective_level(const State& st, std::string_view name) {
    for (const auto& [mod, lvl] : st.overrides) {
        if (mod == name) {
            return lvl;
        }
    }
    return st.default_level;
}

void apply_levels_locked(State& st) {
    for (auto& mod : st.modules) {
        ModuleAccess::set(mod, effective_level(st, mod.name()), st.recent_level);
    }
}

spdlog::level::level_enum to_spdlog(Level lvl) noexcept {
    switch (lvl) {
        case Level::trace:
            return spdlog::level::trace;
        case Level::debug:
            return spdlog::level::debug;
        case Level::info:
            return spdlog::level::info;
        case Level::warn:
            return spdlog::level::warn;
        case Level::error:
            return spdlog::level::err;
        case Level::fatal:
            return spdlog::level::critical;
        case Level::off:
            break;
    }
    return spdlog::level::off;
}

char lower_ascii(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

bool equals_ignore_case(std::string_view a, std::string_view b) noexcept {
    return a.size() == b.size() &&
           std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return lower_ascii(x) == lower_ascii(y); });
}

std::string_view trim(std::string_view s) noexcept {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) {
        s.remove_prefix(1);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) {
        s.remove_suffix(1);
    }
    return s;
}

bool valid_module_name(std::string_view name) noexcept {
    return !name.empty() && std::ranges::all_of(name, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' ||
               c == '.';
    });
}

std::string read_env(const char* name) {
#if defined(_WIN32)
    char* value = nullptr;
    std::size_t size = 0;
    if (_dupenv_s(&value, &size, name) != 0 || value == nullptr) {
        return {};
    }
    const std::unique_ptr<char, decltype(&std::free)> owner{value, &std::free};
    return std::string{value};
#else
    const char* value = std::getenv(name);  // NOLINT(concurrency-mt-unsafe): read once during init
    return value == nullptr ? std::string{} : std::string{value};
#endif
}

void set_error(std::string* error, std::string text) {
    if (error != nullptr) {
        *error = std::move(text);
    }
}

}  // namespace

std::optional<Level> parse_level(std::string_view text) noexcept {
    text = trim(text);
    struct Name {
        std::string_view text;
        Level level;
    };
    static constexpr std::array<Name, 9> kNames{{{.text = "trace", .level = Level::trace},
                                                 {.text = "debug", .level = Level::debug},
                                                 {.text = "info", .level = Level::info},
                                                 {.text = "warn", .level = Level::warn},
                                                 {.text = "warning", .level = Level::warn},
                                                 {.text = "error", .level = Level::error},
                                                 {.text = "fatal", .level = Level::fatal},
                                                 {.text = "critical", .level = Level::fatal},
                                                 {.text = "off", .level = Level::off}}};
    for (const auto& name : kNames) {
        if (equals_ignore_case(text, name.text)) {
            return name.level;
        }
    }
    return std::nullopt;
}

std::string_view to_string(Level level) noexcept {
    switch (level) {
        case Level::trace:
            return "TRACE";
        case Level::debug:
            return "DEBUG";
        case Level::info:
            return "INFO";
        case Level::warn:
            return "WARN";
        case Level::error:
            return "ERROR";
        case Level::fatal:
            return "FATAL";
        case Level::off:
            break;
    }
    return "OFF";
}

std::optional<LevelSpec> parse_level_spec(std::string_view text, std::string* error) {
    LevelSpec spec;
    std::size_t pos = 0;
    while (pos <= text.size()) {
        std::size_t comma = text.find(',', pos);
        if (comma == std::string_view::npos) {
            comma = text.size();
        }
        const std::string_view token = trim(text.substr(pos, comma - pos));
        pos = comma + 1;
        if (token.empty()) {
            continue;
        }
        const std::size_t eq = token.find('=');
        const std::string_view name = eq == std::string_view::npos ? std::string_view{"*"} : trim(token.substr(0, eq));
        const std::string_view level_text = eq == std::string_view::npos ? token : trim(token.substr(eq + 1));
        const auto lvl = parse_level(level_text);
        if (!lvl) {
            set_error(error,
                      std::format("unknown log level '{}' in level spec '{}' (expected trace, debug, info, warn, "
                                  "error, fatal or off)",
                                  level_text, text));
            return std::nullopt;
        }
        if (name == "*") {
            spec.default_level = lvl;
        } else if (!valid_module_name(name)) {
            set_error(error, std::format("invalid module name '{}' in level spec '{}' (letters, digits, '_', '-', '.')",
                                         name, text));
            return std::nullopt;
        } else {
            spec.modules.emplace_back(std::string{name}, *lvl);
        }
    }
    return spec;
}

Level build_default_level() noexcept {
#ifdef NDEBUG
    return Level::info;
#else
    return Level::debug;
#endif
}

bool set_levels(std::string_view spec, std::string* error) {
    const auto parsed = parse_level_spec(spec, error);
    if (!parsed) {
        return false;
    }
    auto& st = state();
    const std::scoped_lock lock{st.mutex};
    if (parsed->default_level) {
        st.default_level = *parsed->default_level;
    }
    for (const auto& [name, lvl] : parsed->modules) {
        auto it = std::ranges::find(st.overrides, name, &std::pair<std::string, Level>::first);
        if (it != st.overrides.end()) {
            it->second = lvl;
        } else {
            st.overrides.emplace_back(name, lvl);
        }
    }
    apply_levels_locked(st);
    return true;
}

Level level(std::string_view module_name) {
    auto& st = state();
    const std::scoped_lock lock{st.mutex};
    return effective_level(st, module_name);
}

Module& module(std::string_view name) {
    auto& st = state();
    const std::scoped_lock lock{st.mutex};
    for (auto& mod : st.modules) {
        if (mod.name() == name) {
            return mod;
        }
    }
    Module& mod = st.modules.emplace_back(std::string{name});
    ModuleAccess::set(mod, effective_level(st, name), st.recent_level);
    return mod;
}

bool init(const Config& config, std::string* error) {
    auto& st = state();
    std::string problems;
    auto add_problem = [&problems](const std::string& text) {
        if (!problems.empty()) {
            problems += "; ";
        }
        problems += text;
    };

    st.ring.reset(config.recent_capacity);
    {
        const std::scoped_lock lock{st.mutex};
        st.default_level = build_default_level();
        st.overrides.clear();
        st.recent_level = config.recent_level;
        apply_levels_locked(st);
    }
    std::string spec_error;
    if (!config.default_levels.empty() && !set_levels(config.default_levels, &spec_error)) {
        add_problem(spec_error);
    }
    if (config.read_env) {
        const std::string env = read_env("OPENA4_LOG");
        if (!env.empty() && !set_levels(env, &spec_error)) {
            add_problem("OPENA4_LOG: " + spec_error);
        }
    }
    if (!config.levels.empty() && !set_levels(config.levels, &spec_error)) {
        add_problem(spec_error);
    }

    std::vector<spdlog::sink_ptr> sinks;
    if (config.console) {
        auto console = std::make_shared<spdlog::sinks::stderr_color_sink_mt>();
        console->set_pattern("%^%v%$");
        sinks.push_back(std::move(console));
    }
    std::filesystem::path file;
    if (!config.file.empty()) {
        try {
            if (config.file.has_parent_path()) {
                std::filesystem::create_directories(config.file.parent_path());
            }
            // spdlog takes narrow (ANSI code page on Windows) names; path::string() converts or throws.
            auto rotating = std::make_shared<spdlog::sinks::rotating_file_sink_mt>(
                config.file.string(), config.max_file_bytes, config.max_files);
            rotating->set_pattern("%v");
            sinks.push_back(std::move(rotating));
            file = config.file;
        } catch (const std::exception& e) {
            add_problem(std::format("cannot open log file '{}': {}", path_str(config.file), e.what()));
        }
    }
    st.dist->set_sinks(std::move(sinks));
    {
        const std::scoped_lock lock{st.mutex};
        st.file = file;
        st.max_files = config.max_files;
    }

    if (!problems.empty()) {
        OA4_LOG_ERROR("core", "logging init: {}", problems);
        set_error(error, problems);
        return false;
    }
    OA4_LOG_DEBUG("core", "logging ready: levels '{}', file '{}', console {}, ring {} lines from {}", config.levels,
                  path_str(file), config.console, config.recent_capacity, to_string(config.recent_level));
    return true;
}

void shutdown() noexcept {
    flush();
    state().dist->set_sinks({});
    const std::scoped_lock lock{state().mutex};
    state().file.clear();
}

void flush() noexcept {
    try {
        state().logger.flush();
    } catch (...) {  // NOLINT(bugprone-empty-catch): flushing is best effort; nothing left to log to
    }
}

std::vector<std::filesystem::path> log_files() {
    std::filesystem::path file;
    std::size_t max_files = 0;
    {
        const std::scoped_lock lock{state().mutex};
        file = state().file;
        max_files = state().max_files;
    }
    std::vector<std::filesystem::path> result;
    if (file.empty()) {
        return result;
    }
    result.push_back(file);
    // spdlog names rotated files "<stem>.<n><ext>".
    for (std::size_t i = 1; i <= max_files; ++i) {
        auto rotated =
            file.parent_path() / (file.stem().string() + "." + std::to_string(i) + file.extension().string());
        std::error_code ec;
        if (std::filesystem::exists(rotated, ec)) {
            result.push_back(std::move(rotated));
        }
    }
    return result;
}

std::vector<std::string> recent_lines() {
    return state().ring.lines();
}

std::string path_str(const std::filesystem::path& path) {
    const std::u8string text = path.u8string();
    return {text.begin(), text.end()};
}

std::string untrusted(std::string_view text, std::size_t max_bytes) {
    std::string out;
    out.reserve(std::min(text.size(), max_bytes) + 16);
    std::size_t i = 0;
    for (; i < text.size() && i < max_bytes; ++i) {
        const auto c = static_cast<unsigned char>(text[i]);
        if ((c < 0x20 && c != '\t') || c == 0x7f) {
            out += std::format("\\x{:02x}", c);
        } else {
            out += static_cast<char>(c);
        }
    }
    if (i < text.size()) {
        // Drop a multi-byte sequence the cut left incomplete.
        std::size_t lead = out.size();
        while (lead > 0 && (static_cast<unsigned char>(out[lead - 1]) & 0xC0U) == 0x80U) {
            --lead;
        }
        if (lead > 0 && static_cast<unsigned char>(out[lead - 1]) >= 0xC0U) {
            const auto b = static_cast<unsigned char>(out[lead - 1]);
            const std::size_t need = b >= 0xF0U ? 4 : (b >= 0xE0U ? 3 : 2);
            if (out.size() - (lead - 1) < need) {
                out.resize(lead - 1);
            }
        }
        out += std::format("...({} bytes)", text.size());
    }
    return out;
}

std::uint64_t thread_id() noexcept {
    thread_local const std::uint64_t id = internal::os_thread_id();
    return id;
}

namespace detail {

void emit(Module& mod, Level lvl, const std::source_location& loc, std::string_view fmt,
          std::format_args args) noexcept {
    auto& st = state();
    try {
        thread_local std::string line;  // reused: no allocation per line after warm-up
        line.clear();
        const auto now = std::chrono::floor<std::chrono::milliseconds>(std::chrono::system_clock::now());
        std::format_to(std::back_inserter(line), "{:%F %T}Z {:<5} [{}] t{} {} ({}:{}): ", now, to_string(lvl),
                       mod.name(), thread_id(), short_function_name(loc.function_name()),
                       relative_source_path(loc.file_name()), loc.line());
        try {
            std::vformat_to(std::back_inserter(line), fmt, args);
        } catch (const std::exception& e) {
            std::format_to(std::back_inserter(line), "<log format error: {}; format '{}'>", e.what(), fmt);
        }
        st.ring.push(line);  // the gate already checked the ring level
        if (lvl >= ModuleAccess::sink_level(mod)) {
            st.logger.log(to_spdlog(lvl), spdlog::string_view_t{line.data(), line.size()});
            if (lvl == Level::fatal) {
                st.logger.flush();
            }
        }
    } catch (...) {  // NOLINT(bugprone-empty-catch): logging must never throw into the caller
    }
}

std::string_view short_function_name(std::string_view pretty) noexcept {
    // Find the parameter list: the first '(' outside template brackets, skipping compiler-specific tokens.
    constexpr std::string_view kAnonymous = "(anonymous namespace)";
    constexpr std::string_view kOperatorCall = "operator()";
    constexpr std::string_view kOperatorCallMsvc = "operator ()";
    int angle_depth = 0;
    std::size_t name_start = 0;
    std::size_t i = 0;
    while (i < pretty.size()) {
        const char c = pretty[i];
        if (pretty.substr(i).starts_with(kAnonymous)) {
            i += kAnonymous.size();
            continue;
        }
        if (pretty.substr(i).starts_with(kOperatorCall)) {
            i += kOperatorCall.size();
            continue;
        }
        if (pretty.substr(i).starts_with(kOperatorCallMsvc)) {
            i += kOperatorCallMsvc.size();
            continue;
        }
        if (c == '<') {
            ++angle_depth;
        } else if (c == '>' && angle_depth > 0) {
            --angle_depth;
        } else if (angle_depth == 0 && c == ' ') {
            name_start = i + 1;
        } else if (angle_depth == 0 && c == '(') {
            return name_start < i ? pretty.substr(name_start, i - name_start) : pretty;
        }
        ++i;
    }
    return pretty.substr(std::min(name_start, pretty.size()));
}

std::string_view relative_source_path(std::string_view path) noexcept {
    constexpr std::string_view kRoot = OA4_SOURCE_ROOT;
    auto same = [](char a, char b) {
        if ((a == '\\' || a == '/') && (b == '\\' || b == '/')) {
            return true;
        }
#if defined(_WIN32)
        return lower_ascii(a) == lower_ascii(b);
#else
        return a == b;
#endif
    };
    if (kRoot.empty() || path.size() <= kRoot.size() || !std::equal(kRoot.begin(), kRoot.end(), path.begin(), same)) {
        // A compiler cache (ccache base_dir) compiles with paths relative to the build folder: drop the leading
        // "../" and "./" steps, leaving the path below the repository root.
        while (path.starts_with("../") || path.starts_with("..\\") || path.starts_with("./") ||
               path.starts_with(".\\")) {
            path.remove_prefix(path[1] == '.' ? 3 : 2);
        }
        return path;
    }
    path.remove_prefix(kRoot.size());
    while (!path.empty() && (path.front() == '/' || path.front() == '\\')) {
        path.remove_prefix(1);
    }
    return path;
}

}  // namespace detail

namespace internal {

std::string_view to_dec(std::uint64_t value, NumberBuffer& buffer) noexcept {
    std::size_t pos = buffer.size();
    do {
        buffer[--pos] = static_cast<char>('0' + (value % 10));
        value /= 10;
    } while (value != 0 && pos > 0);
    return {buffer.data() + pos, buffer.size() - pos};
}

std::string_view to_hex(std::uint64_t value, NumberBuffer& buffer) noexcept {
    constexpr std::string_view kDigits = "0123456789abcdef";
    std::size_t pos = buffer.size();
    do {
        buffer[--pos] = kDigits[value & 0xFU];
        value >>= 4U;
    } while (value != 0 && pos > 2);
    buffer[--pos] = 'x';
    buffer[--pos] = '0';
    return {buffer.data() + pos, buffer.size() - pos};
}

std::uint64_t os_thread_id() noexcept {
#if defined(_WIN32)
    return GetCurrentThreadId();
#elif defined(__APPLE__)
    std::uint64_t id = 0;
    pthread_threadid_np(nullptr, &id);
    return id;
#else
    return static_cast<std::uint64_t>(syscall(SYS_gettid));
#endif
}

std::size_t write_recent_lines(const RawOut& out) noexcept {
    return state().ring.write_crash_safe(out);
}

}  // namespace internal

}  // namespace oa4::log
