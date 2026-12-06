#include "oa4/platform/restart.hpp"

#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <format>
#include <string>
#include <vector>

#include "oa4/core/log.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
// after windows.h
#include <shellapi.h>
#else
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#endif

namespace oa4::platform {
namespace {

#ifdef _WIN32
std::string to_utf8(std::wstring_view w) {
    if (w.empty()) {
        return {};
    }
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(n > 0 ? n : 0), '\0');
    if (n > 0) {
        WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
    }
    return out;
}

std::wstring to_wide(std::string_view s) {
    if (s.empty()) {
        return {};
    }
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(n > 0 ? n : 0), L'\0');
    if (n > 0) {
        MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    }
    return out;
}

std::string last_error_text(DWORD code) {
    wchar_t* buffer = nullptr;
    const DWORD n = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, code, 0,
        reinterpret_cast<wchar_t*>(&buffer), 0, nullptr);  // NOLINT(*-reinterpret-cast): the API's convention
    std::string text = n > 0 ? to_utf8({buffer, n}) : std::string{};
    LocalFree(buffer);
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' ')) {
        text.pop_back();
    }
    return std::format("{} (error {})", text.empty() ? "unknown error" : text, code);
}

// The full path of this executable (long paths included).
std::wstring own_executable() {
    std::wstring path(MAX_PATH, L'\0');
    for (;;) {
        const DWORD n = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (n == 0) {
            return {};
        }
        if (n < path.size()) {
            path.resize(n);
            return path;
        }
        path.resize(path.size() * 2);  // truncated
    }
}
#else
// The file to start again: the AppImage itself inside one (its mount point goes away with it), else this executable.
std::string own_executable(std::string* error) {
    if (const char* appimage = std::getenv("APPIMAGE");
        appimage != nullptr && *appimage != '\0') {  // NOLINT(*-mt-unsafe)
        return appimage;
    }
#ifdef __APPLE__
    std::uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::string path(size, '\0');
    if (_NSGetExecutablePath(path.data(), &size) != 0) {
        *error = "_NSGetExecutablePath failed";
        return {};
    }
    path.resize(std::strlen(path.c_str()));
    return path;
#else
    std::string path(4096, '\0');
    const ssize_t n = readlink("/proc/self/exe", path.data(), path.size());
    if (n <= 0 || static_cast<std::size_t>(n) >= path.size()) {
        *error = std::format("readlink /proc/self/exe failed: {}", std::strerror(errno));  // NOLINT(*-mt-unsafe)
        return {};
    }
    path.resize(static_cast<std::size_t>(n));
    return path;
#endif
}
#endif

}  // namespace

std::vector<std::string> own_arguments(int argc, const char* const* argv) {
    std::vector<std::string> args;
#ifdef _WIN32
    int count = 0;
    if (wchar_t** wide = CommandLineToArgvW(GetCommandLineW(), &count); wide != nullptr) {
        for (int i = 1; i < count; ++i) {
            args.push_back(to_utf8(wide[i]));
        }
        LocalFree(static_cast<void*>(wide));
        return args;
    }
    OA4_LOG_WARN("platform", "CommandLineToArgvW failed: {}; using main()'s arguments",
                 last_error_text(GetLastError()));
#endif
    for (int i = 1; i < argc; ++i) {
        args.emplace_back(argv[i]);  // NOLINT(*-pointer-arithmetic)
    }
    return args;
}

std::string quote_windows_argument(std::string_view arg) {
    if (!arg.empty() && arg.find_first_of(" \t\n\v\"") == std::string_view::npos) {
        return std::string{arg};
    }
    std::string out = "\"";
    std::size_t backslashes = 0;
    for (const char c : arg) {
        if (c == '\\') {
            ++backslashes;
            continue;
        }
        // Backslashes count as escapes only before a quote: double them there and escape the quote itself.
        out.append(c == '"' ? backslashes * 2 + 1 : backslashes, '\\');
        out += c;
        backslashes = 0;
    }
    out.append(backslashes * 2, '\\');  // before the closing quote
    out += '"';
    return out;
}

std::string windows_command_line(std::string_view program, std::span<const std::string> args) {
    // argv[0] follows simpler rules (no escapes, a path has no quotes): always in quotes.
    std::string line = "\"" + std::string{program} + "\"";
    for (const std::string& a : args) {
        line += ' ';
        line += quote_windows_argument(a);
    }
    return line;
}

bool restart_self(std::span<const std::string> args, std::string* error) {
    std::string unused;
    std::string& why = error != nullptr ? *error : unused;
#ifdef _WIN32
    const std::wstring exe = own_executable();
    if (exe.empty()) {
        why = "the path of the program is unknown: " + last_error_text(GetLastError());
        return false;
    }
    std::wstring line = to_wide(windows_command_line(to_utf8(exe), args));
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    // The new process inherits the working folder (relative --data / --user-dir stay valid), no handles.
    if (CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi) == 0) {
        why = std::format("cannot start {}: {}", to_utf8(exe), last_error_text(GetLastError()));
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
#else
    const std::string exe = own_executable(&why);
    if (exe.empty()) {
        return false;
    }
    std::vector<std::string> owned;
    owned.reserve(args.size() + 1);
    owned.push_back(exe);
    owned.insert(owned.end(), args.begin(), args.end());
    std::vector<char*> argv;
    argv.reserve(owned.size() + 1);
    for (std::string& a : owned) {
        argv.push_back(a.data());
    }
    argv.push_back(nullptr);
    execv(exe.c_str(), argv.data());
    why = std::format("cannot start {}: {}", exe, std::strerror(errno));  // NOLINT(*-mt-unsafe)
    return false;
#endif
}

}  // namespace oa4::platform
