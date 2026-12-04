// selftest-crash [segv|abort|exception]: crashes on purpose inside nested OA4_LOG_SCOPEs so the crash report can be
// checked (tests/cli/check_crash_report.cmake). A worker thread holds its own scope to show multi-thread output.
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <thread>

#include "command.hpp"
#include "oa4/core/crash.hpp"
#include "oa4/core/log.hpp"

#if defined(_MSC_VER)
#define OA4_NOINLINE __declspec(noinline)
#else
#define OA4_NOINLINE [[gnu::noinline]]
#endif

namespace {

OA4_NOINLINE void throw_selftest_exception(const std::string& kind) {
    throw std::runtime_error("selftest: unhandled exception (kind " + kind + ")");
}

// noexcept: the exception cannot reach main()'s catch and goes to std::terminate -> crash handler.
OA4_NOINLINE void crash_now(const std::string& kind) noexcept {  // NOLINT(bugprone-exception-escape)
    OA4_LOG_WARN("cli", "selftest-crash: crashing now ({})", kind);
    if (kind == "abort") {
        std::abort();
    } else if (kind == "exception") {
        throw_selftest_exception(kind);
    } else {
        // Non-null invalid address: a real access violation that UBSan's null check does not intercept.
        const volatile std::uintptr_t address = 0x10;
        *reinterpret_cast<volatile int*>(address) = 1;  // NOLINT(performance-no-int-to-ptr)
    }
}

OA4_NOINLINE void tick_train(int train, int x, int y, const std::string& kind) {
    OA4_LOG_SCOPE("TickTrain", "train={} x={} y={}", train, x, y);
    OA4_LOG_INFO("cli", "selftest-crash: train {} at ({}, {})", train, x, y);
    crash_now(kind);
}

OA4_NOINLINE void load_map(const std::string& file, int slot, const std::string& kind) {
    OA4_LOG_SCOPE("LoadMap", "file={} slot={}", file, slot);
    OA4_LOG_INFO("cli", "selftest-crash: loading map {} into slot {}", file, slot);
    tick_train(7, 17, 42, kind);
}

void start_worker() {
    std::atomic<bool> ready{false};
    std::thread{[&ready] {
        OA4_LOG_SCOPE("SelftestWorker", "worker={} job={}", 1, "idle");
        ready.store(true);
        ready.notify_one();
        for (;;) {
            std::this_thread::sleep_for(std::chrono::hours(1));  // keeps its scope open until the process dies
        }
    }}.detach();
    ready.wait(false);
}

int run(const oa4::cli::Context& ctx) {
    const std::string kind = ctx.args.empty() ? std::string{"segv"} : std::string{ctx.args[0]};
    if (ctx.args.size() > 1 || (kind != "segv" && kind != "abort" && kind != "exception")) {
        OA4_LOG_ERROR("cli", "selftest-crash: expected one of segv, abort, exception, got '{}' ({} arguments)", kind,
                      ctx.args.size());
        return oa4::cli::kExitUsage;
    }
    OA4_LOG_SCOPE("SelftestCrash", "kind={}", kind);
    // Example of an app info provider as the game will install it.
    oa4::crash::install(
        {.report_dir = ctx.crash_dir, .app_info = [kind] {
             return oa4::crash::AppInfo{
                 {"edition", "selftest"}, {"game date", "1995-04-01"}, {"cash", "123456700"}, {"selftest kind", kind}};
         }});
    start_worker();
    OA4_LOG_INFO("cli", "selftest-crash: starting, kind {}, reports in '{}'", kind, oa4::log::path_str(ctx.crash_dir));
    OA4_LOG_DEBUG("cli", "selftest-crash: debug marker {}", 4711);  // below the default level, still in the report
    load_map("SELFTEST.MAP", 3, kind);
    OA4_LOG_ERROR("cli", "selftest-crash: still alive after crash kind {}", kind);
    return oa4::cli::kExitError;
}

const oa4::cli::Registration kRegistration{{.name = "selftest-crash",
                                            .arguments = "[segv|abort|exception]",
                                            .summary = "crash on purpose and write a crash report (test)",
                                            .run = &run}};

}  // namespace
