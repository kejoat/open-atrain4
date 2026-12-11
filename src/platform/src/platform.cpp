#include "oa4/platform/platform.hpp"

#include <SDL3/SDL.h>

#include <atomic>
#include <cctype>
#include <format>
#include <string>
#include <system_error>

// Only for SDL_SetMainReady(): our main() stays a plain main().
#define SDL_MAIN_HANDLED
#define SDL_MAIN_NOIMPL
#include <SDL3/SDL_main.h>

#include "oa4/core/log.hpp"
#include "oa4/core/version.hpp"
#include "oa4/platform/audio.hpp"
#include "oa4/platform/window.hpp"
#include "sdl_error.hpp"

namespace oa4::platform {
namespace {

std::atomic<bool> g_alive{false};

std::string version_text(int v) {
    return std::format("{}.{}.{}", SDL_VERSIONNUM_MAJOR(v), SDL_VERSIONNUM_MINOR(v), SDL_VERSIONNUM_MICRO(v));
}

std::string_view text_or(const char* text, std::string_view fallback) {
    return text != nullptr ? std::string_view{text} : fallback;
}

// SDL's own messages go to the "sdl" log module at the matching level.
void SDLCALL sdl_log_output(void* /*userdata*/, int category, SDL_LogPriority priority, const char* message) {
    const std::string_view text = text_or(message, "");
    switch (priority) {
        case SDL_LOG_PRIORITY_TRACE:
        case SDL_LOG_PRIORITY_VERBOSE:
            OA4_LOG_TRACE("sdl", "[cat {}] {}", category, text);
            break;
        case SDL_LOG_PRIORITY_DEBUG:
            OA4_LOG_DEBUG("sdl", "[cat {}] {}", category, text);
            break;
        case SDL_LOG_PRIORITY_INFO:
            OA4_LOG_INFO("sdl", "[cat {}] {}", category, text);
            break;
        case SDL_LOG_PRIORITY_WARN:
            OA4_LOG_WARN("sdl", "[cat {}] {}", category, text);
            break;
        case SDL_LOG_PRIORITY_ERROR:
        case SDL_LOG_PRIORITY_CRITICAL:
            OA4_LOG_ERROR("sdl", "[cat {}] {}", category, text);
            break;
        default:
            OA4_LOG_INFO("sdl", "[cat {} prio {}] {}", category, static_cast<int>(priority), text);
            break;
    }
}

void set_hint(const char* name, const char* value, SDL_HintPriority priority = SDL_HINT_NORMAL) {
    if (!SDL_SetHintWithPriority(name, value, priority)) {
        detail::warn_sdl_error("SDL_SetHintWithPriority", std::format("{}={}", name, value));
    }
}

std::string list_video_drivers() {
    std::string list;
    const int count = SDL_GetNumVideoDrivers();
    for (int i = 0; i < count; ++i) {
        list += (i == 0 ? "" : ",");
        list += text_or(SDL_GetVideoDriver(i), "?");
    }
    return list;
}

// Current mode of the primary display in pixels (points x pixel density); 0x0 when unknown.
void primary_display_pixels(int& w, int& h) {
    w = 0;
    h = 0;
    const SDL_DisplayID id = SDL_GetPrimaryDisplay();
    const SDL_DisplayMode* mode = id != 0 ? SDL_GetCurrentDisplayMode(id) : nullptr;
    if (mode != nullptr && mode->w > 0 && mode->h > 0) {
        const float d = mode->pixel_density > 0.0F ? mode->pixel_density : 1.0F;
        w = static_cast<int>(static_cast<float>(mode->w) * d + 0.5F);
        h = static_cast<int>(static_cast<float>(mode->h) * d + 0.5F);
    }
}

std::string describe_primary_display() {
    const SDL_DisplayID id = SDL_GetPrimaryDisplay();
    if (id == 0) {
        return std::format("unknown ({})", text_or(SDL_GetError(), ""));
    }
    const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(id);
    std::string text = std::format("'{}'", text_or(SDL_GetDisplayName(id), "?"));
    if (mode != nullptr) {
        text += std::format(" {}x{} @ {:.2f} Hz, pixel density {:.2f}, format {}", mode->w, mode->h, mode->refresh_rate,
                            mode->pixel_density, text_or(SDL_GetPixelFormatName(mode->format), "?"));
    }
    text += std::format(", content scale {:.2f}", SDL_GetDisplayContentScale(id));
    SDL_Rect usable{};
    if (SDL_GetDisplayUsableBounds(id, &usable)) {
        text += std::format(", usable {}x{}", usable.w, usable.h);
    }
    return text;
}

}  // namespace

Platform::Platform(const InitOptions& options) : headless_(options.headless) {
    OA4_LOG_SCOPE("Platform::Platform", "app={} headless={}", options.app_name, options.headless);
    if (g_alive.exchange(true)) {
        OA4_LOG_ERROR("platform", "a second Platform was created while one is alive (app={})", options.app_name);
        throw PlatformError("Platform", "", "only one oa4::platform::Platform may exist at a time");
    }
    // We use our own main(), not SDL_main.h.
    SDL_SetMainReady();
    SDL_SetLogOutputFunction(sdl_log_output, nullptr);
    if (log::level("sdl") <= log::Level::debug) {
        SDL_SetLogPriorities(log::level("sdl") == log::Level::trace ? SDL_LOG_PRIORITY_VERBOSE
                                                                    : SDL_LOG_PRIORITY_DEBUG);
    }

    const Version v = version();
    const std::string app_version = std::format("{}.{}.{}", v.major, v.minor, v.patch);
    if (!SDL_SetAppMetadata(options.app_name.c_str(), app_version.c_str(), nullptr)) {
        detail::warn_sdl_error("SDL_SetAppMetadata", options.app_name);
    }
    // ADR 0007: raw mouse in relative mode, no OS acceleration curve, no extra speed scale.
    set_hint(SDL_HINT_MOUSE_RELATIVE_SYSTEM_SCALE, "0");
    set_hint(SDL_HINT_MOUSE_RELATIVE_SPEED_SCALE, "1");
    if (options.headless) {
        set_hint(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE);
        set_hint(SDL_HINT_AUDIO_DRIVER, "dummy", SDL_HINT_OVERRIDE);
        set_windows_hidden(true);  // #453
        set_audio_silent(true);    // also for AudioOutput, which sets the dummy driver itself
        set_hint(SDL_HINT_RENDER_DRIVER, "software", SDL_HINT_OVERRIDE);
    }

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
        const std::string drivers = list_video_drivers();
        SDL_SetLogOutputFunction(SDL_GetDefaultLogOutputFunction(), nullptr);
        g_alive = false;
        detail::throw_sdl_error(
            "SDL_Init", std::format("flags=VIDEO|EVENTS headless={} available video drivers={} "
                                    "SDL_VIDEO_DRIVER={}",
                                    options.headless, drivers, text_or(SDL_getenv("SDL_VIDEO_DRIVER"), "(unset)")));
    }

    info_.sdl_compiled = version_text(SDL_VERSION);
    info_.sdl_linked = version_text(SDL_GetVersion());
    info_.sdl_revision = text_or(SDL_GetRevision(), "?");
    info_.platform = text_or(SDL_GetPlatform(), "?");
    info_.video_driver = text_or(SDL_GetCurrentVideoDriver(), "?");
    info_.display = describe_primary_display();
    primary_display_pixels(info_.display_width, info_.display_height);
    OA4_LOG_INFO("platform", "SDL {} (compiled against {}, revision {}) on {}", info_.sdl_linked, info_.sdl_compiled,
                 info_.sdl_revision, info_.platform);
    OA4_LOG_INFO("platform", "video driver '{}' (available: {}), primary display {}", info_.video_driver,
                 list_video_drivers(), info_.display);
}

Platform::~Platform() {
    OA4_LOG_DEBUG("platform", "SDL_Quit");
    SDL_Quit();
    set_audio_silent(false);
    set_windows_hidden(false);
    SDL_SetLogOutputFunction(SDL_GetDefaultLogOutputFunction(), nullptr);
    g_alive = false;
}

bool show_error_box(const std::string& title, const std::string& message) {
    if (!SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title.c_str(), message.c_str(), nullptr)) {
        OA4_LOG_WARN("platform", "message box '{}' not shown: {}", title, SDL_GetError());
        return false;
    }
    return true;
}

std::string clipboard_text() {
    char* text = SDL_GetClipboardText();  // never null; "" on failure
    if (text == nullptr) {
        return {};
    }
    std::string out(text);
    SDL_free(text);
    return out;
}

bool open_folder(const std::filesystem::path& folder) {
    // Only ever a folder: the system opens a file:// URL of a file with its associated program (an .exe would run).
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);  // a fresh install has no mods folder yet
    if (!std::filesystem::is_directory(folder, ec)) {
        OA4_LOG_WARN("platform", "cannot open folder {}: not a folder", folder.string());
        return false;
    }
    // file:// URL with the path in UTF-8, characters outside the URL-safe set percent-encoded.
    std::string url = "file://";
    const auto u8 = folder.generic_u8string();
    const std::string path(u8.begin(), u8.end());
    if (path.empty() || path.front() != '/') {
        url += '/';  // "C:/..." -> "file:///C:/..."
    }
    for (const char ch : path) {
        const auto c = static_cast<unsigned char>(ch);
        if (std::isalnum(c) != 0 || c == '/' || c == '-' || c == '_' || c == '.' || c == '~' || c == ':') {
            url += ch;
        } else {
            url += std::format("%{:02X}", c);
        }
    }
    if (!SDL_OpenURL(url.c_str())) {
        OA4_LOG_WARN("platform", "cannot open folder {} ({}): {}", folder.string(), url, SDL_GetError());
        return false;
    }
    OA4_LOG_INFO("platform", "opened folder {}", folder.string());
    return true;
}

std::string preferred_language() {
    int count = 0;
    SDL_Locale** locales = SDL_GetPreferredLocales(&count);
    std::string language;
    if (locales != nullptr && count > 0 && locales[0] != nullptr && locales[0]->language != nullptr) {
        language = locales[0]->language;
        for (char& c : language) {
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
    }
    SDL_free(static_cast<void*>(locales));
    OA4_LOG_DEBUG("platform", "preferred language '{}'", language);
    return language;
}

}  // namespace oa4::platform
