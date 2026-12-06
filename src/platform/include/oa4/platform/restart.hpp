#pragma once
// Starting the running program again with other arguments (the title menu's KLASS. STARTEN, ui.md 5.3): Windows
// starts a new process (CreateProcessW) and the caller then ends this one; Linux and macOS replace this process
// (execv), inside an AppImage with the AppImage file ($APPIMAGE). Needs no Platform; call it after the window and SDL
// are gone and the log is shut down, since the new process opens them again.
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace oa4::platform {

// The program's own arguments without argv[0], in UTF-8: on Windows read from GetCommandLineW (the char** of main()
// is in the ANSI code page and loses characters outside it), elsewhere argv[1..argc).
[[nodiscard]] std::vector<std::string> own_arguments(int argc, const char* const* argv);

// One argument quoted for a Windows command line so that CommandLineToArgvW (and the MSVC runtime) read it back
// unchanged: unquoted when it has no space, tab, newline or quote and is not empty; otherwise in quotes with the
// backslashes before a quote and before the closing quote doubled.
[[nodiscard]] std::string quote_windows_argument(std::string_view arg);

// A whole Windows command line: the program path (always quoted) and the quoted arguments, separated by spaces.
[[nodiscard]] std::string windows_command_line(std::string_view program, std::span<const std::string> args);

// Starts this program again with `args` (UTF-8, without argv[0]). Windows: true when the new process was started (the
// caller ends this one). Elsewhere it returns only on failure. On failure false and a message in `error`.
bool restart_self(std::span<const std::string> args, std::string* error);

}  // namespace oa4::platform
