#pragma once
// Platform layer: the only module that talks to SDL3 (plan section 2 "Platform.Sdl", ADR 0001). Its headers expose
// no SDL types; window, events, audio and timing are wrapped in own types.
//
//   oa4::platform::Platform platform({.app_name = "openA4-viewer"});
//   oa4::platform::Window window({.title = "OpenA4"});
//
// Errors: every failed SDL call logs an ERROR with the call, the values passed and SDL_GetError(), then throws
// PlatformError.
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace oa4::platform {

class PlatformError : public std::runtime_error {
public:
    PlatformError(std::string call, std::string sdl_error, const std::string& message)
        : std::runtime_error(message), call_(std::move(call)), sdl_error_(std::move(sdl_error)) {}

    // Name of the failed SDL function, e.g. "SDL_CreateWindow".
    [[nodiscard]] const std::string& call() const noexcept { return call_; }
    // SDL_GetError() at the time of the failure.
    [[nodiscard]] const std::string& sdl_error() const noexcept { return sdl_error_; }

private:
    std::string call_;
    std::string sdl_error_;
};

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct InitOptions {
    std::string app_name = "OpenA4";
    // Dummy video and audio drivers and the software renderer (CI smoke tests, machines without a display). Set
    // with override priority, so SDL_VIDEO_DRIVER etc. in the environment cannot undo it.
    bool headless = false;
};
// NOLINTEND(readability-redundant-member-init)

// Versions and drivers, for logs, crash reports and the diagnostics panel.
// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct SystemInfo {
    std::string sdl_compiled{};  // "3.4.22"
    std::string sdl_linked{};
    std::string sdl_revision{};
    std::string platform{};      // "Windows", "Linux", ...
    std::string video_driver{};  // "windows", "x11", "wayland", "dummy", ...
    std::string display{};       // primary display: name, mode, refresh rate, content scale
    int display_width = 0;       // primary display, current mode in pixels; 0 when unknown
    int display_height = 0;
};
// NOLINTEND(readability-redundant-member-init)

// Owns SDL initialisation (video + events): exactly one instance at a time, created before any Window and
// destroyed after the last one. Also routes SDL's own log messages into the "sdl" log module.
class Platform {
public:
    explicit Platform(const InitOptions& options);
    Platform(const Platform&) = delete;
    Platform& operator=(const Platform&) = delete;
    Platform(Platform&&) = delete;
    Platform& operator=(Platform&&) = delete;
    ~Platform();

    [[nodiscard]] const SystemInfo& info() const noexcept { return info_; }
    [[nodiscard]] bool headless() const noexcept { return headless_; }

private:
    SystemInfo info_;
    bool headless_ = false;
};

// Shows a folder in the system's file manager (mods folder of the mod manager). False (logged) when it cannot.
bool open_folder(const std::filesystem::path& folder);

// A system message box with an error (UTF-8), modal until closed; works without a Platform (SDL allows it before
// SDL_Init). False (logged) when it cannot be shown.
bool show_error_box(const std::string& title, const std::string& message);

// Text of the system clipboard (UTF-8), empty when there is none. Needs a live Platform.
[[nodiscard]] std::string clipboard_text();

// Language code of the user's first preferred locale ("de", "en", ...), lower case; empty when unknown. Needs a live
// Platform.
[[nodiscard]] std::string preferred_language();

}  // namespace oa4::platform
