#pragma once
// Crash handler and support bundles (ADR 0003).
//
//   oa4::crash::install({.report_dir = "logs", .app_info = [] { return AppInfo{{"edition", "German CD"}}; }});
//
// On an unhandled C++ exception (std::terminate), a Windows SEH exception or a POSIX signal (SIGSEGV, SIGABRT,
// SIGFPE, SIGILL, SIGBUS) a report crash-<UTC time>.txt is written to report_dir: version, reason, the active
// OA4_LOG_SCOPE chains of all threads, the stack trace, the last log lines and the app info. On Windows a minidump
// (.dmp, same name) is written next to it.
//
// Limits (best effort): the report is written from inside the crashing process. The safe sections (header, scopes,
// raw stack addresses, log lines) use no heap and no blocking locks and are written first, unbuffered, so they
// survive if a later step fails; symbol resolution (cpptrace) and the app info callback allocate and may fail after
// heap corruption. POSIX stack overflows are only caught on threads that called install() (sigaltstack is
// per-thread). Under AddressSanitizer, ASan reports memory faults itself before this handler runs.

#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace oa4::crash {

using AppInfo = std::vector<std::pair<std::string, std::string>>;  // key/value lines, e.g. {"cash", "1234500"}
using AppInfoProvider = std::function<AppInfo()>;

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct Options {
    std::filesystem::path report_dir{};  // created by install()
    AppInfoProvider app_info{};          // optional; called while writing a report (may run in a signal handler)
    bool minidump = true;                // Windows only
};
// NOLINTEND(readability-redundant-member-init)

// Installs the handlers (once per process) or replaces the options of an earlier install(). Returns false and
// logs an ERROR if the report directory cannot be created.
bool install(const Options& options, std::string* error = nullptr);

// Writes a report now without terminating (e.g. after a FATAL error). Returns the report path, empty on failure.
std::filesystem::path write_report(std::string_view reason);

// Folder of the reports, empty before install().
[[nodiscard]] std::filesystem::path report_dir();

// Copies the log files (oa4::log::log_files()), the crash reports and minidumps of report_dir() and the given
// extra files into a new folder <out_dir>/opena4-support-<UTC time>/ with a manifest.txt. Zipping comes later.
// Missing files are listed in the manifest, not treated as errors. `extra_info` lines follow the provider's in the
// manifest's [app info] (e.g. the CLI's list of installed mods, which has no game). Returns the folder, empty on
// failure. Personal data: in the text files (logs, reports, manifest) the user's home folder, which holds the user
// name, is written as "~" (hide_home_folder); the logs also name a mod index address the player set; minidumps (.dmp)
// are copied as they are and hold parts of the game's memory.
//
// The home folder (USERPROFILE on Windows, HOME elsewhere) as UTF-8, empty if unknown or too short to be personal.
[[nodiscard]] std::string home_folder();
// `text` with every spelling of `home` (as is, with '/' or '\' separators, with doubled backslashes as in JSON;
// ASCII case ignored on Windows) replaced by "~". An empty `home` leaves the text as it is.
[[nodiscard]] std::string hide_home_folder(std::string_view text, std::string_view home);
std::filesystem::path write_support_bundle(const std::filesystem::path& out_dir,
                                           std::span<const std::filesystem::path> extra_files = {},
                                           std::string* error = nullptr, const AppInfo& extra_info = {});

}  // namespace oa4::crash
