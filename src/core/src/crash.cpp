// Crash handler: std::terminate, Windows SEH / POSIX signals -> crash-<UTC time>.txt (+ minidump on Windows).
// The report body is written by write_body() with unbuffered raw writes; the order puts everything that is safe in
// a signal handler (no heap, no blocking locks) before the steps that allocate (symbols, app info). See crash.hpp.
#include "oa4/core/crash.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cpptrace/basic.hpp>
#include <cpptrace/utils.hpp>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <exception>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <typeinfo>

#include "log_internal.hpp"
#include "oa4/core/log.hpp"
#include "oa4/core/version.hpp"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// dbghelp.h needs windows.h first.
#include <dbghelp.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#define OA4_CRASH_STR2(x) #x
#define OA4_CRASH_STR(x) OA4_CRASH_STR2(x)

namespace oa4::crash {

namespace {

using log::internal::NumberBuffer;
using log::internal::RawOut;

#if defined(_WIN32)
using NativeChar = wchar_t;
constexpr std::string_view kSeparator = "\\";
#else
using NativeChar = char;
constexpr std::string_view kSeparator = "/";
#endif

// ---------------------------------------------------------------------------------------------------------------
// Fixed-capacity strings for the crash path (no heap; silently truncate).

template <class Char, std::size_t N>
class FixedString {
public:
    void append(std::basic_string_view<Char> text) noexcept {
        const std::size_t n = std::min(text.size(), N - 1 - length_);
        std::ranges::copy(text.substr(0, n), buffer_.begin() + static_cast<std::ptrdiff_t>(length_));
        length_ += n;
        buffer_[length_] = Char{};
    }
    void append_ascii(std::string_view text) noexcept {
        for (const char c : text) {
            if (length_ + 1 >= N) {
                break;
            }
            buffer_[length_++] = static_cast<Char>(c);
        }
        buffer_[length_] = Char{};
    }
    void append_dec(std::uint64_t value) noexcept {
        NumberBuffer num{};
        append_ascii(log::internal::to_dec(value, num));
    }
    void append_hex(std::uint64_t value) noexcept {
        NumberBuffer num{};
        append_ascii(log::internal::to_hex(value, num));
    }
    void clear() noexcept {
        length_ = 0;
        buffer_[0] = Char{};
    }
    [[nodiscard]] std::basic_string_view<Char> view() const noexcept { return {buffer_.data(), length_}; }
    [[nodiscard]] const Char* c_str() const noexcept { return buffer_.data(); }
    [[nodiscard]] bool full() const noexcept { return length_ + 1 >= N; }

private:
    std::array<Char, N> buffer_{};
    std::size_t length_ = 0;
};

using Text = FixedString<char, 512>;
constexpr std::size_t kMaxPath = 4096;

// ---------------------------------------------------------------------------------------------------------------
// Time without locale or heap: std::time() is async-signal-safe, the civil date is computed by hand.

struct UtcTime {
    std::int64_t year;
    unsigned month, day, hour, minute, second;
};

UtcTime utc_now() noexcept {
    const std::int64_t t = std::time(nullptr);
    const std::int64_t days = t >= 0 ? t / 86400 : (t - 86399) / 86400;
    const std::int64_t secs = t - days * 86400;
    // Howard Hinnant's civil_from_days.
    const std::int64_t z = days + 719468;
    const std::int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const auto doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    const unsigned d = doy - (153 * mp + 2) / 5 + 1;
    const unsigned m = mp < 10 ? mp + 3 : mp - 9;
    const std::int64_t y = static_cast<std::int64_t>(yoe) + era * 400 + (m <= 2 ? 1 : 0);
    return {.year = y,
            .month = m,
            .day = d,
            .hour = static_cast<unsigned>(secs / 3600),
            .minute = static_cast<unsigned>((secs % 3600) / 60),
            .second = static_cast<unsigned>(secs % 60)};
}

template <std::size_t N>
void append_2(FixedString<char, N>& s, unsigned v) noexcept {
    if (v < 10) {
        s.append_ascii("0");
    }
    s.append_dec(v);
}

// "20261204T134512Z" (file names)
template <std::size_t N>
void append_stamp(FixedString<char, N>& s, const UtcTime& t) noexcept {
    s.append_dec(static_cast<std::uint64_t>(t.year));
    append_2(s, t.month);
    append_2(s, t.day);
    s.append_ascii("T");
    append_2(s, t.hour);
    append_2(s, t.minute);
    append_2(s, t.second);
    s.append_ascii("Z");
}

// "2026-12-04 13:45:12 UTC" (report text)
template <std::size_t N>
void append_readable(FixedString<char, N>& s, const UtcTime& t) noexcept {
    s.append_dec(static_cast<std::uint64_t>(t.year));
    s.append_ascii("-");
    append_2(s, t.month);
    s.append_ascii("-");
    append_2(s, t.day);
    s.append_ascii(" ");
    append_2(s, t.hour);
    s.append_ascii(":");
    append_2(s, t.minute);
    s.append_ascii(":");
    append_2(s, t.second);
    s.append_ascii(" UTC");
}

// ---------------------------------------------------------------------------------------------------------------
// Raw, unbuffered file output (each write goes straight to the OS, so partial reports survive a second fault).

class RawFile {
public:
    RawFile() = default;
    RawFile(const RawFile&) = delete;
    RawFile& operator=(const RawFile&) = delete;
    RawFile(RawFile&&) = delete;
    RawFile& operator=(RawFile&&) = delete;
    ~RawFile() { close(); }

    // Creates a new file; fails if it exists (so two reports in one second do not overwrite each other).
    bool create_new(const NativeChar* path) noexcept {
#if defined(_WIN32)
        handle_ =
            CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        return handle_ != INVALID_HANDLE_VALUE;
#else
        fd_ = ::open(path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);  // NOLINT(*-vararg)
        return fd_ >= 0;
#endif
    }

    void write(std::string_view text) noexcept {
        while (!text.empty()) {
#if defined(_WIN32)
            DWORD written = 0;
            const auto chunk = static_cast<DWORD>(std::min<std::size_t>(text.size(), 1U << 20U));
            if (handle_ == INVALID_HANDLE_VALUE || WriteFile(handle_, text.data(), chunk, &written, nullptr) == 0 ||
                written == 0) {
                return;
            }
#else
            if (fd_ < 0) {
                return;
            }
            const ssize_t result = ::write(fd_, text.data(), text.size());
            if (result <= 0) {
                return;
            }
            const auto written = static_cast<std::size_t>(result);
#endif
            text.remove_prefix(written);
        }
    }

    void close() noexcept {
#if defined(_WIN32)
        if (handle_ != INVALID_HANDLE_VALUE) {
            CloseHandle(handle_);
            handle_ = INVALID_HANDLE_VALUE;
        }
#else
        if (fd_ >= 0) {
            ::close(fd_);
            fd_ = -1;
        }
#endif
    }

    [[nodiscard]] RawOut out() noexcept {
        return {.context = this, .function = [](void* self, std::string_view text) noexcept {
                    static_cast<RawFile*>(self)->write(text);
                }};
    }

private:
#if defined(_WIN32)
    HANDLE handle_ = INVALID_HANDLE_VALUE;
#else
    int fd_ = -1;
#endif
};

void write_stderr(std::string_view text) noexcept {
#if defined(_WIN32)
    const HANDLE err = GetStdHandle(STD_ERROR_HANDLE);
    DWORD written = 0;
    if (err != nullptr && err != INVALID_HANDLE_VALUE) {
        WriteFile(err, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
    }
#else
    const ssize_t ignored = ::write(STDERR_FILENO, text.data(), text.size());
    static_cast<void>(ignored);
#endif
}

// ---------------------------------------------------------------------------------------------------------------
// Installed state. Read by the crash path without locks (written only by install()).

struct State {
    std::mutex mutex;  // serialises install() and option reads outside the crash path
    Options options;
    FixedString<NativeChar, kMaxPath> dir_native;  // report folder, native encoding
    FixedString<char, kMaxPath> dir_utf8;          // report folder for messages
    bool installed = false;
};

State& state() {
    static State instance;
    return instance;
}

std::atomic<std::uint64_t> g_report_owner{0};  // OS thread id of the thread writing a report, 0 = none

// Claims the report writer. Returns false if this thread already crashed while reporting (nested fault: give up).
// Another thread that crashes meanwhile waits here until the first report ends the process.
bool begin_report(bool wait_for_others) noexcept {
    const std::uint64_t self = log::internal::os_thread_id();
    std::uint64_t expected = 0;
    if (g_report_owner.compare_exchange_strong(expected, self)) {
        return true;
    }
    if (expected == self || !wait_for_others) {
        return false;
    }
    for (;;) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
}

void end_report() noexcept {
    g_report_owner.store(0);
}

constexpr std::string_view kPlatform =
#if defined(_WIN32)
    "Windows";
#elif defined(__APPLE__)
    "macOS";
#elif defined(__linux__)
    "Linux";
#else
    "unknown OS";
#endif

constexpr std::string_view kCompiler =
#if defined(__clang__)
    "Clang " OA4_CRASH_STR(__clang_major__) "." OA4_CRASH_STR(__clang_minor__);
#elif defined(__GNUC__)
    "GCC " OA4_CRASH_STR(__GNUC__) "." OA4_CRASH_STR(__GNUC_MINOR__);
#elif defined(_MSC_VER)
    "MSVC " OA4_CRASH_STR(_MSC_FULL_VER);
#else
    "unknown compiler";
#endif

constexpr std::string_view kBuild =
#if defined(NDEBUG)
    "release"
#else
    "debug"
#endif
#if defined(__SANITIZE_ADDRESS__)
    ", AddressSanitizer"
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
    ", AddressSanitizer"
#endif
#endif
    ;

constexpr std::size_t kMaxFrames = 128;
std::array<cpptrace::frame_ptr, kMaxFrames> g_frames{};
cpptrace::safe_object_frame g_object_frame{};  // 4 KB: static, the crash path runs on one thread at a time

std::uint64_t process_id() noexcept {
#if defined(_WIN32)
    return GetCurrentProcessId();
#else
    return static_cast<std::uint64_t>(::getpid());
#endif
}

// Report sections; `exception` is the EXCEPTION_POINTERS* on Windows (minidump), else nullptr.
void write_body(const RawOut& out, std::string_view reason, std::string_view report_name, void* exception) noexcept {
    Text line;
    NumberBuffer num{};
    out("OpenA4 crash report\n===================\nversion:  ");
    out(version_string());
    line.clear();
    append_readable(line, utc_now());
    out("\ntime:     ");
    out(line.view());
    out("\nprocess:  ");
    out(log::internal::to_dec(process_id(), num));
    out("\nthread:   t");
    out(log::internal::to_dec(log::internal::os_thread_id(), num));
    out("\nplatform: ");
    out(kPlatform);
    out(", ");
    out(kCompiler);
    out(", ");
    out(kBuild);
    out("\nreason:   ");
    out(reason);
    out("\n\n== Active scopes (OA4_LOG_SCOPE, outermost first) ==\n");
    log::internal::write_all_scopes(out);

    // Raw addresses first: signal-safe, and usable with addr2line / a debugger if symbolization fails below.
    std::size_t frame_count = 0;
    out("\n== Stack trace (raw addresses, innermost first; the top frames are the crash handler) ==\n");
    if (cpptrace::can_signal_safe_unwind()) {
        frame_count = cpptrace::safe_generate_raw_trace(g_frames.data(), g_frames.size());
        const bool objects = cpptrace::can_get_safe_object_frame();
        for (std::size_t i = 0; i < frame_count; ++i) {
            out("#");
            out(log::internal::to_dec(i, num));
            out(" ");
            out(log::internal::to_hex(g_frames[i], num));
            if (objects) {
                cpptrace::get_safe_object_frame(g_frames[i], &g_object_frame);
                out(" ");
                out(std::string_view{g_object_frame.object_path, std::ranges::find(g_object_frame.object_path, '\0')});
                out("+");
                out(log::internal::to_hex(g_object_frame.address_relative_to_object_start, num));
            }
            out("\n");
        }
    } else {
        out("(signal-safe unwinding not available on this platform; see the symbolized trace)\n");
    }

    out("\n== Last log lines (oldest first) ==\n");
    if (log::internal::write_recent_lines(out) == 0) {
        out("(none)\n");
    }

    // From here on the heap is used (best effort).
    out("\n== Stack trace (symbolized) ==\n");
    try {
        cpptrace::stacktrace trace;
        if (frame_count > 0) {
            cpptrace::raw_trace raw;
            raw.frames.assign(g_frames.begin(), g_frames.begin() + static_cast<std::ptrdiff_t>(frame_count));
            trace = raw.resolve();
        } else {
            trace = cpptrace::generate_trace();
        }
        out(trace.to_string(false));
        out("\n");
    } catch (const std::exception& e) {
        out("(symbolization failed: ");
        out(e.what());
        out(")\n");
    } catch (...) {
        out("(symbolization failed)\n");
    }

    out("\n== App info ==\n");
    try {
        const AppInfoProvider& provider = state().options.app_info;
        if (provider) {
            for (const auto& [key, value] : provider()) {
                out(key);
                out(": ");
                out(value);
                out("\n");
            }
        } else {
            out("(no provider installed)\n");
        }
    } catch (const std::exception& e) {
        out("(app info provider failed: ");
        out(e.what());
        out(")\n");
    } catch (...) {
        out("(app info provider failed)\n");
    }

#if defined(_WIN32)
    out("\n== Minidump ==\n");
    if (!state().options.minidump) {
        out("(disabled)\n");
    } else {
        FixedString<NativeChar, kMaxPath> dump_path;
        dump_path.append(state().dir_native.view());
        dump_path.append_ascii(kSeparator);
        dump_path.append_ascii(report_name);
        dump_path.append_ascii(".dmp");
        const HANDLE file =
            CreateFileW(dump_path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            out("(cannot create ");
            out(report_name);
            out(".dmp, error ");
            out(log::internal::to_dec(GetLastError(), num));
            out(")\n");
        } else {
            MINIDUMP_EXCEPTION_INFORMATION info{GetCurrentThreadId(), static_cast<EXCEPTION_POINTERS*>(exception),
                                                FALSE};
            const auto type = static_cast<MINIDUMP_TYPE>(MiniDumpWithIndirectlyReferencedMemory |
                                                         MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules);
            const BOOL ok = MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file, type,
                                              exception != nullptr ? &info : nullptr, nullptr, nullptr);
            const DWORD error = GetLastError();
            CloseHandle(file);
            out(report_name);
            if (ok != 0) {
                out(".dmp (same folder)\n");
            } else {
                out(".dmp: MiniDumpWriteDump failed, error ");
                out(log::internal::to_hex(error, num));
                out("\n");
            }
        }
    }
#else
    static_cast<void>(exception);
    static_cast<void>(report_name);
#endif
    out("\n== End of report ==\n");
}

// Creates crash-<stamp>[-n].txt in the report folder and writes the report. Returns false if no file could be
// created. `name_out` receives the file name without extension.
bool write_report_file(std::string_view reason, void* exception, FixedString<char, 64>& name_out) noexcept {
    const State& st = state();
    if (!st.installed) {
        write_stderr("openA4: crash before oa4::crash::install(); no report written. Reason: ");
        write_stderr(reason);
        write_stderr("\n");
        return false;
    }
    const UtcTime now = utc_now();
    RawFile file;
    for (unsigned attempt = 0; attempt < 100; ++attempt) {
        name_out.clear();
        name_out.append_ascii("crash-");
        append_stamp(name_out, now);
        if (attempt > 0) {
            name_out.append_ascii("-");
            name_out.append_dec(attempt);
        }
        FixedString<NativeChar, kMaxPath> path;
        path.append(st.dir_native.view());
        path.append_ascii(kSeparator);
        path.append_ascii(name_out.view());
        path.append_ascii(".txt");
        if (file.create_new(path.c_str())) {
            break;
        }
        if (attempt == 99) {
            write_stderr("openA4: cannot create a crash report in ");
            write_stderr(st.dir_utf8.view());
            write_stderr(". Reason: ");
            write_stderr(reason);
            write_stderr("\n");
            return false;
        }
    }
    write_body(file.out(), reason, name_out.view(), exception);
    file.close();
    return true;
}

// Entry point of all fatal paths.
void report_crash(std::string_view reason, void* exception) noexcept {
    if (!begin_report(true)) {
        return;  // nested fault inside the handler: fall through to the default action
    }
    FixedString<char, 64> name;
    if (write_report_file(reason, exception, name)) {
        write_stderr("openA4: crashed (");
        write_stderr(reason);
        write_stderr("); report written to ");
        write_stderr(state().dir_utf8.view());
        write_stderr(kSeparator);
        write_stderr(name.view());
        write_stderr(".txt\n");
    }
    // The owner stays set: the process is about to die, and a second fault must not write another report.
}

std::string describe_current_exception() {
    const std::exception_ptr current = std::current_exception();
    if (!current) {
        return "std::terminate called without an active exception";
    }
    try {
        std::rethrow_exception(current);
    } catch (const std::exception& e) {
        return "unhandled C++ exception " + cpptrace::demangle(typeid(e).name()) + ": " + e.what();
    } catch (...) {
        return "unhandled C++ exception of a type not derived from std::exception";
    }
}

[[noreturn]] void on_terminate() noexcept {
    std::string reason;
    try {
        reason = describe_current_exception();
    } catch (...) {
        reason = "std::terminate (could not describe the exception)";
    }
    report_crash(reason, nullptr);
    std::abort();  // the SIGABRT handler sees the report owner and does not write a second report
}

// ---------------------------------------------------------------------------------------------------------------
// Platform handlers.

#if defined(_WIN32)

constexpr DWORD kMsvcCppException = 0xE06D7363;  // "msc" SEH code of a thrown C++ exception
LPTOP_LEVEL_EXCEPTION_FILTER g_previous_filter = nullptr;

std::string_view seh_name(DWORD code) noexcept {
    switch (code) {
        case EXCEPTION_ACCESS_VIOLATION:
            return "EXCEPTION_ACCESS_VIOLATION";
        case EXCEPTION_STACK_OVERFLOW:
            return "EXCEPTION_STACK_OVERFLOW";
        case EXCEPTION_INT_DIVIDE_BY_ZERO:
            return "EXCEPTION_INT_DIVIDE_BY_ZERO";
        case EXCEPTION_ILLEGAL_INSTRUCTION:
            return "EXCEPTION_ILLEGAL_INSTRUCTION";
        case EXCEPTION_PRIV_INSTRUCTION:
            return "EXCEPTION_PRIV_INSTRUCTION";
        case EXCEPTION_IN_PAGE_ERROR:
            return "EXCEPTION_IN_PAGE_ERROR";
        case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:
            return "EXCEPTION_ARRAY_BOUNDS_EXCEEDED";
        case EXCEPTION_BREAKPOINT:
            return "EXCEPTION_BREAKPOINT";
        case EXCEPTION_DATATYPE_MISALIGNMENT:
            return "EXCEPTION_DATATYPE_MISALIGNMENT";
        case kMsvcCppException:
            return "unhandled C++ exception (type unknown, no CRT filter)";
        default:
            return "SEH exception";
    }
}

LONG WINAPI seh_filter(EXCEPTION_POINTERS* info) {
    const EXCEPTION_RECORD& record = *info->ExceptionRecord;
    if (record.ExceptionCode == kMsvcCppException && g_previous_filter != nullptr) {
        return g_previous_filter(info);  // the CRT filter calls std::terminate -> on_terminate (knows the type)
    }
    Text reason;
    reason.append_ascii(seh_name(record.ExceptionCode));
    reason.append_ascii(" (code ");
    reason.append_hex(record.ExceptionCode);
    reason.append_ascii(") at ");
    reason.append_hex(reinterpret_cast<std::uintptr_t>(record.ExceptionAddress));
    if ((record.ExceptionCode == EXCEPTION_ACCESS_VIOLATION || record.ExceptionCode == EXCEPTION_IN_PAGE_ERROR) &&
        record.NumberParameters >= 2) {
        const ULONG_PTR op = record.ExceptionInformation[0];
        reason.append_ascii(op == 0 ? ", reading " : (op == 8 ? ", executing " : ", writing "));
        reason.append_hex(record.ExceptionInformation[1]);
    }
    report_crash(reason.view(), info);
    return EXCEPTION_EXECUTE_HANDLER;  // terminate quietly with the exception code as exit code
}

void abort_handler(int /*signal*/) {
    report_crash("SIGABRT (abort() called)", nullptr);
    // Returning lets the CRT finish abort() with exit code 3.
}

void install_platform_handlers() {
    g_previous_filter = SetUnhandledExceptionFilter(&seh_filter);
    std::signal(SIGABRT, &abort_handler);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);  // no message box / WER from abort()
    SetErrorMode(GetErrorMode() | SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    ULONG guarantee = 64U * 1024U;  // stack left for the filter after EXCEPTION_STACK_OVERFLOW (this thread)
    SetThreadStackGuarantee(&guarantee);
}

#else

constexpr std::array<int, 5> kSignals{SIGSEGV, SIGABRT, SIGFPE, SIGILL, SIGBUS};
alignas(16) std::array<std::byte, std::size_t{1024} * 1024> g_alt_stack{};  // symbolization needs a lot of stack

std::string_view signal_name(int sig) noexcept {
    switch (sig) {
        case SIGSEGV:
            return "SIGSEGV (invalid memory access)";
        case SIGABRT:
            return "SIGABRT (abort() called)";
        case SIGFPE:
            return "SIGFPE (arithmetic error)";
        case SIGILL:
            return "SIGILL (illegal instruction)";
        case SIGBUS:
            return "SIGBUS (bus error)";
        default:
            return "signal";
    }
}

void signal_handler(int sig, siginfo_t* info, void* /*context*/) {
    Text reason;
    reason.append_ascii(signal_name(sig));
    if (sig != SIGABRT && info != nullptr) {
        reason.append_ascii(" at address ");
        reason.append_hex(reinterpret_cast<std::uintptr_t>(info->si_addr));
        if (sig == SIGSEGV) {
            reason.append_ascii(info->si_code == SEGV_MAPERR   ? " (address not mapped)"
                                : info->si_code == SEGV_ACCERR ? " (access not permitted)"
                                                               : "");
        }
    }
    report_crash(reason.view(), nullptr);
    // Default action, so the exit status and core dump show the original signal.
    struct sigaction dfl{};
    dfl.sa_handler = SIG_DFL;  // NOLINT(*-union-access)
    sigemptyset(&dfl.sa_mask);
    static_cast<void>(sigaction(sig, &dfl, nullptr));
    static_cast<void>(raise(sig));
}

void install_platform_handlers() {
    stack_t alt{};
    alt.ss_sp = g_alt_stack.data();
    alt.ss_size = g_alt_stack.size();
    if (sigaltstack(&alt, nullptr) != 0) {
        OA4_LOG_WARN("core", "crash handler: sigaltstack failed (errno {}); stack overflows will not be reported",
                     errno);
    }
    for (const int sig : kSignals) {
        struct sigaction action{};
        action.sa_sigaction = &signal_handler;  // NOLINT(*-union-access)
        sigemptyset(&action.sa_mask);
        action.sa_flags = static_cast<decltype(action.sa_flags)>(SA_SIGINFO | SA_ONSTACK | SA_RESETHAND);
        if (sigaction(sig, &action, nullptr) != 0) {
            OA4_LOG_WARN("core", "crash handler: sigaction({}) failed (errno {})", sig, errno);
        }
    }
}

#endif

std::string utc_stamp() {
    FixedString<char, 32> stamp;
    append_stamp(stamp, utc_now());
    return std::string{stamp.view()};
}

}  // namespace

bool install(const Options& options, std::string* error) {
    OA4_LOG_SCOPE("CrashInstall", "dir={}", log::path_str(options.report_dir));
    State& st = state();
    std::error_code ec;
    const std::filesystem::path dir = std::filesystem::absolute(options.report_dir, ec);
    if (!ec) {
        std::filesystem::create_directories(dir, ec);
    }
    const auto& native = dir.native();
    if (ec || options.report_dir.empty() || native.size() + 64 >= kMaxPath) {
        const std::string text =
            std::format("cannot use crash report folder '{}': {}", log::path_str(options.report_dir),
                        ec ? ec.message() : std::string{"empty or too long"});
        OA4_LOG_ERROR("core", "{}", text);
        if (error != nullptr) {
            *error = text;
        }
        return false;
    }
    {
        const std::scoped_lock lock{st.mutex};
        st.options = options;
        st.options.report_dir = dir;
        st.dir_native.clear();
        st.dir_native.append(native);
        st.dir_utf8.clear();
        st.dir_utf8.append(log::path_str(dir));
        if (!st.installed) {
            std::set_terminate(&on_terminate);
            install_platform_handlers();
            st.installed = true;
        }
    }
    OA4_LOG_DEBUG("core", "crash handler installed, reports go to '{}'", log::path_str(dir));
    return true;
}

std::filesystem::path write_report(std::string_view reason) {
    if (!begin_report(false)) {
        OA4_LOG_ERROR("core", "crash report not written (another report is in progress), reason: {}", reason);
        return {};
    }
    log::flush();
    FixedString<char, 64> name;
    const bool ok = write_report_file(reason, nullptr, name);
    end_report();
    if (!ok) {
        OA4_LOG_ERROR("core", "crash report not written to '{}', reason: {}", log::path_str(report_dir()), reason);
        return {};
    }
    auto path = report_dir() / (std::string{name.view()} + ".txt");
    OA4_LOG_INFO("core", "report written to '{}' (reason: {})", log::path_str(path), reason);
    return path;
}

std::filesystem::path report_dir() {
    const std::scoped_lock lock{state().mutex};
    return state().installed ? state().options.report_dir : std::filesystem::path{};
}

std::string home_folder() {
#if defined(_WIN32)
    std::array<wchar_t, 1024> buffer{};
    const DWORD length = GetEnvironmentVariableW(L"USERPROFILE", buffer.data(), static_cast<DWORD>(buffer.size()));
    if (length == 0 || length >= buffer.size()) {
        return {};
    }
    const std::filesystem::path home(std::wstring_view(buffer.data(), length));
#else
    const char* value = std::getenv("HOME");  // NOLINT(concurrency-mt-unsafe): read once, nobody sets it
    if (value == nullptr) {
        return {};
    }
    const std::filesystem::path home(value);
#endif
    // "/" or "C:\" would replace every path separator: only a folder below the root is personal.
    if (home.relative_path().empty()) {
        return {};
    }
    std::string text = log::path_str(home);
    while (text.size() > 1 && (text.back() == '/' || text.back() == '\\')) {
        text.pop_back();
    }
    return text;
}

std::string hide_home_folder(std::string_view text, std::string_view home) {
    if (home.empty()) {
        return std::string(text);
    }
    std::string forward(home);
    std::ranges::replace(forward, '\\', '/');
    std::string backward(home);
    std::ranges::replace(backward, '/', '\\');
    std::string doubled;  // JSON-escaped backslashes
    for (const char c : backward) {
        doubled += c == '\\' ? std::string("\\\\") : std::string(1, c);
    }
#if defined(_WIN32)
    constexpr bool kIgnoreCase = true;  // drive letters and folder names are case-insensitive
#else
    constexpr bool kIgnoreCase = false;
#endif
    const auto same = [](char a, char b) {
        const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
        return kIgnoreCase ? lower(a) == lower(b) : a == b;
    };
    std::string out(text);
    for (const std::string& spelling : {doubled, backward, forward}) {  // longest first
        std::string next;
        next.reserve(out.size());
        auto from = out.cbegin();
        while (true) {
            const auto at = std::search(from, out.cend(), spelling.cbegin(), spelling.cend(), same);
            next.append(from, at);
            if (at == out.cend()) {
                break;
            }
            const auto end = at + static_cast<std::ptrdiff_t>(spelling.size());
            const bool longer_name = end != out.cend() && (std::isalnum(static_cast<unsigned char>(*end)) != 0 ||
                                                           *end == '_' || *end == '-' || *end == '.');
            if (longer_name) {  // "/home/janet" is not below "/home/jane"
                next += *at;
                from = at + 1;
                continue;
            }
            next += '~';
            from = end;
        }
        out = std::move(next);
    }
    return out;
}

std::filesystem::path write_support_bundle(const std::filesystem::path& out_dir,
                                           std::span<const std::filesystem::path> extra_files, std::string* error,
                                           const AppInfo& extra_info) {
    OA4_LOG_SCOPE("SupportBundle", "out={} extra_files={} extra_info={}", log::path_str(out_dir), extra_files.size(),
                  extra_info.size());
    log::flush();
    namespace fs = std::filesystem;
    fs::path folder = out_dir / ("opena4-support-" + utc_stamp());
    std::error_code ec;
    fs::create_directories(folder, ec);
    if (ec) {
        const std::string text =
            std::format("cannot create support bundle folder '{}': {}", log::path_str(folder), ec.message());
        OA4_LOG_ERROR("core", "{}", text);
        if (error != nullptr) {
            *error = text;
        }
        return {};
    }

    std::string manifest = std::format(
        "OpenA4 support bundle\nversion: {}\ncreated: {}\n", version_string(),
        std::format("{:%F %T} UTC", std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now())));
    std::size_t copied = 0;
    std::size_t missing = 0;
    const std::string home = home_folder();
    // Text files with the home folder (user name) written as "~"; minidumps and other binary files as they are.
    const auto copy_text = [&home](const fs::path& source, const fs::path& target, std::error_code& copy_ec) {
        std::ifstream in{source, std::ios::binary};
        std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        if (!in && !in.eof()) {
            copy_ec = std::make_error_code(std::errc::io_error);
            return;
        }
        std::ofstream out{target, std::ios::binary | std::ios::trunc};
        out << hide_home_folder(text, home);
        if (!out) {
            copy_ec = std::make_error_code(std::errc::io_error);
        }
    };
    auto copy_into = [&](const fs::path& source, const fs::path& sub, const std::string& prefix) {
        const fs::path target_dir = folder / sub;
        const fs::path target = target_dir / (prefix + source.filename().string());
        std::error_code copy_ec;
        fs::create_directories(target_dir, copy_ec);
        const std::string ext = source.extension().string();
        if (!copy_ec && (ext == ".txt" || ext == ".log")) {
            if (fs::is_regular_file(source, copy_ec)) {
                copy_text(source, target, copy_ec);
            } else if (!copy_ec) {
                copy_ec = std::make_error_code(std::errc::no_such_file_or_directory);
            }
        } else if (!copy_ec) {
            fs::copy_file(source, target, fs::copy_options::overwrite_existing, copy_ec);
        }
        if (copy_ec) {
            ++missing;
            manifest += std::format("missing: {} ({})\n", log::path_str(source), copy_ec.message());
            OA4_LOG_WARN("core", "support bundle: cannot copy '{}' to '{}': {}", log::path_str(source),
                         log::path_str(target), copy_ec.message());
            return;
        }
        ++copied;
        manifest += std::format("{}/{}\n", log::path_str(sub), log::path_str(target.filename()));
    };

    manifest += "\n[logs]\n";
    for (const auto& file : log::log_files()) {
        copy_into(file, "logs", "");
    }
    manifest += "\n[crash reports]\n";
    if (const fs::path reports = report_dir(); !reports.empty()) {
        for (const auto& entry : fs::directory_iterator(reports, ec)) {
            const std::string name = entry.path().filename().string();
            const std::string ext = entry.path().extension().string();
            if (entry.is_regular_file() && name.starts_with("crash-") && (ext == ".txt" || ext == ".dmp")) {
                copy_into(entry.path(), "crash", "");
            }
        }
        if (ec) {
            manifest += std::format("(cannot list '{}': {})\n", log::path_str(reports), ec.message());
        }
    } else {
        manifest += "(crash handler not installed)\n";
    }
    // The same app info as a crash report (e.g. the game's active mods with versions and package hashes, M8.12).
    manifest += "\n[app info]\n";
    AppInfoProvider provider;
    {
        const std::scoped_lock lock{state().mutex};
        provider = state().installed ? state().options.app_info : AppInfoProvider{};
    }
    if (!provider) {
        manifest += extra_info.empty() ? "(no provider installed)\n" : "";
    } else {
        try {
            for (const auto& [key, value] : provider()) {
                manifest += std::format("{}: {}\n", key, value);
            }
        } catch (const std::exception& e) {
            manifest += std::format("(app info provider failed: {})\n", e.what());
            OA4_LOG_WARN("core", "support bundle: app info provider failed: {}", e.what());
        }
    }
    for (const auto& [key, value] : extra_info) {
        manifest += std::format("{}: {}\n", key, value);
    }
    manifest += "\n[extra files]\n";
    std::size_t index = 0;
    for (const auto& file : extra_files) {
        copy_into(file, "extra", std::to_string(++index) + "-");  // prefix: same names from different folders
    }
    manifest += "\nZip archives are planned; for now send this whole folder.\n";

    std::ofstream out{folder / "manifest.txt", std::ios::binary};
    out << hide_home_folder(manifest, home);
    if (!out) {
        OA4_LOG_ERROR("core", "support bundle: cannot write '{}'", log::path_str(folder / "manifest.txt"));
    }
    OA4_LOG_INFO("core", "support bundle written to '{}': {} files copied, {} missing", log::path_str(folder), copied,
                 missing);
    return folder;
}

}  // namespace oa4::crash
