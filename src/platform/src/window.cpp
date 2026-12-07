#include "oa4/platform/window.hpp"

#include <SDL3/SDL.h>
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlrenderer3.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>

#include "oa4/core/log.hpp"
#include "oa4/render/edge_fill.hpp"
#include "sdl_error.hpp"

namespace oa4::platform {

static_assert(keys::escape == SDLK_ESCAPE);
static_assert(keys::enter == SDLK_RETURN);
static_assert(keys::space == SDLK_SPACE);
static_assert(keys::f1 == SDLK_F1);
static_assert(keys::f11 == SDLK_F11);
static_assert(keys::f_first == SDLK_F1 && keys::f_last == SDLK_F12);
static_assert(keys::ascii('t') == SDLK_T);
static_assert(keys::ascii('0') == SDLK_0);

namespace {

std::string_view text_or(const char* text, std::string_view fallback) {
    return text != nullptr ? std::string_view{text} : fallback;
}

std::uint16_t translate_mods(SDL_Keymod m) {
    std::uint16_t out = 0;
    if ((m & SDL_KMOD_SHIFT) != 0) {
        out |= mods::shift;
    }
    if ((m & SDL_KMOD_CTRL) != 0) {
        out |= mods::ctrl;
    }
    if ((m & SDL_KMOD_ALT) != 0) {
        out |= mods::alt;
    }
    if ((m & SDL_KMOD_GUI) != 0) {
        out |= mods::gui;
    }
    return out;
}

// A failed icon costs only the icon: the dummy video driver (headless runs, CI) and some Wayland compositors have none.
void set_window_icon(SDL_Window* window, const render::Rgba32Image& icon) {
    const std::size_t expected = icon.pitch() * static_cast<std::size_t>(std::max(icon.size.h, 0));
    if (icon.size.w <= 0 || icon.size.h <= 0 || icon.bytes.size() != expected) {
        OA4_LOG_WARN("platform", "window icon ignored: {}x{} with {} bytes (expected {})", icon.size.w, icon.size.h,
                     icon.bytes.size(), expected);
        return;
    }
    SDL_Surface* surface = SDL_CreateSurface(icon.size.w, icon.size.h, SDL_PIXELFORMAT_RGBA32);
    if (surface == nullptr) {
        detail::warn_sdl_error("SDL_CreateSurface", std::format("icon {}x{}", icon.size.w, icon.size.h));
        return;
    }
    for (int y = 0; y < icon.size.h; ++y) {
        std::memcpy(static_cast<std::uint8_t*>(surface->pixels) +
                        static_cast<std::size_t>(y) * static_cast<std::size_t>(surface->pitch),
                    icon.bytes.data() + static_cast<std::size_t>(y) * icon.pitch(), icon.pitch());
    }
    if (!SDL_SetWindowIcon(window, surface)) {
        OA4_LOG_DEBUG("platform", "no window icon ({}x{}): {}", icon.size.w, icon.size.h, text_or(SDL_GetError(), ""));
    }
    SDL_DestroySurface(surface);
}

// Largest multiple of 640x480 (in points) that fits into 90% of the primary display's usable area.
render::Size automatic_window_size() {
    constexpr render::Size base = render::kClassicSize;
    SDL_Rect usable{};
    const SDL_DisplayID display = SDL_GetPrimaryDisplay();
    if (display == 0 || !SDL_GetDisplayUsableBounds(display, &usable) || usable.w <= 0 || usable.h <= 0) {
        OA4_LOG_DEBUG("platform", "no usable display bounds ({}); window size {}x{}", text_or(SDL_GetError(), ""),
                      base.w, base.h);
        return base;
    }
    const int k = std::max(1, std::min(usable.w * 9 / 10 / base.w, usable.h * 9 / 10 / base.h));
    return {base.w * k, base.h * k};
}

}  // namespace

struct Window::Impl {
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    SDL_Texture* texture = nullptr;
    render::Size texture_size{};
    bool texture_smooth = false;
    const render::Rgba32Image* uploaded = nullptr;  // the image the texture holds (partial uploads build on it)
    // Backdrop in the bars (set_backdrop): its own texture, uploaded when the generation changes.
    const render::Rgba32Image* backdrop = nullptr;
    std::uint64_t backdrop_generation = 0;
    SDL_Texture* backdrop_texture = nullptr;
    std::function<void(const render::Rgba32Image&)> grab;
    render::Size backdrop_size{};
    std::uint64_t backdrop_uploaded = 0;
    bool backdrop_valid = false;  // backdrop_texture holds backdrop_uploaded
    // Game pointer over the canvas (set_pointer_overlay): small texture, uploaded when the generation changes.
    const render::Rgba32Image* pointer = nullptr;
    std::uint64_t pointer_generation = 0;
    std::uint64_t pointer_uploaded = 0;
    render::Point pointer_pos{};
    SDL_Texture* pointer_texture = nullptr;
    render::Size pointer_size{};
    bool pointer_valid = false;
    bool imgui = false;          // context + both backends ready
    bool imgui_context = false;  // partial set-up, for cleanup after a failed init
    bool imgui_platform = false;
    bool imgui_renderer = false;
    ImGuiStyle base_style{};  // unscaled, for set_ui_scale
    float ui_scale = 1.0F;
    bool imgui_frame = false;    // begin_ui_frame() called, ImGui::Render() pending
    bool cursor_hidden = false;  // set_system_cursor_visible(false): re-applied after the ImGui backend touched it
    RendererInfo info;

    Impl() = default;
    Impl(const Impl&) = delete;
    Impl& operator=(const Impl&) = delete;
    Impl(Impl&&) = delete;
    Impl& operator=(Impl&&) = delete;
    ~Impl() { destroy(); }

    void destroy() noexcept {
        if (imgui_renderer) {
            ImGui_ImplSDLRenderer3_Shutdown();
        }
        if (imgui_platform) {
            ImGui_ImplSDL3_Shutdown();
        }
        if (imgui_context) {
            ImGui::DestroyContext();
        }
        imgui = imgui_renderer = imgui_platform = imgui_context = false;
        if (texture != nullptr) {
            SDL_DestroyTexture(texture);
            texture = nullptr;
        }
        if (backdrop_texture != nullptr) {
            SDL_DestroyTexture(backdrop_texture);
            backdrop_texture = nullptr;
        }
        if (pointer_texture != nullptr) {
            SDL_DestroyTexture(pointer_texture);
            pointer_texture = nullptr;
        }
        if (renderer != nullptr) {
            SDL_DestroyRenderer(renderer);
            renderer = nullptr;
        }
        if (window != nullptr) {
            SDL_DestroyWindow(window);
            window = nullptr;
        }
    }

    void ensure_texture(render::Size size, bool smooth) {
        if (texture == nullptr || texture_size != size) {
            OA4_LOG_SCOPE("Window::ensure_texture", "size={}x{}", size.w, size.h);
            if (texture != nullptr) {
                SDL_DestroyTexture(texture);
                texture = nullptr;
            }
            texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, size.w, size.h);
            if (texture == nullptr) {
                detail::throw_sdl_error("SDL_CreateTexture",
                                        std::format("RGBA32 streaming {}x{} renderer={} max={}", size.w, size.h,
                                                    info.name, info.max_texture_size));
            }
            // The canvas is always opaque (alpha 255): copying instead of blending gives the same pixels, cheaper.
            if (!SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_NONE)) {
                detail::warn_sdl_error("SDL_SetTextureBlendMode", "none");
            }
            texture_size = size;
            texture_smooth = !smooth;  // force the scale mode below
            uploaded = nullptr;
            OA4_LOG_DEBUG("platform", "canvas texture {}x{} created", size.w, size.h);
        }
        if (texture_smooth != smooth) {
            const SDL_ScaleMode mode = smooth ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST;
            if (!SDL_SetTextureScaleMode(texture, mode)) {
                detail::warn_sdl_error("SDL_SetTextureScaleMode", smooth ? "linear" : "nearest");
            }
            texture_smooth = smooth;
        }
    }

    // Draws the backdrop into the bars around `dest`; false when there is none for this output size (then the caller
    // clears to black).
    bool draw_backdrop(render::Rect dest, int out_w, int out_h) {
        if (backdrop == nullptr || backdrop->size != render::Size{out_w, out_h} ||
            backdrop->bytes.size() != backdrop->pitch() * static_cast<std::size_t>(out_h) ||
            (info.max_texture_size > 0 && (out_w > info.max_texture_size || out_h > info.max_texture_size))) {
            return false;
        }
        const std::vector<render::Rect> bars = render::bar_rects({out_w, out_h}, dest);
        if (backdrop_texture == nullptr || backdrop_size != backdrop->size) {
            OA4_LOG_SCOPE("Window::draw_backdrop", "size={}x{}", out_w, out_h);
            if (backdrop_texture != nullptr) {
                SDL_DestroyTexture(backdrop_texture);
            }
            backdrop_texture =
                SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, out_w, out_h);
            backdrop_valid = false;
            if (backdrop_texture == nullptr) {
                detail::warn_sdl_error("SDL_CreateTexture", std::format("backdrop {}x{} renderer={} max={}", out_w,
                                                                        out_h, info.name, info.max_texture_size));
                return false;
            }
            backdrop_size = backdrop->size;
            if (!SDL_SetTextureBlendMode(backdrop_texture, SDL_BLENDMODE_NONE) ||
                !SDL_SetTextureScaleMode(backdrop_texture, SDL_SCALEMODE_NEAREST)) {
                detail::warn_sdl_error("SDL_SetTexture*Mode", "backdrop");
            }
        }
        if (!backdrop_valid || backdrop_uploaded != backdrop_generation) {
            // Only the bars hold the fill (a new generation comes with every change of dest).
            for (const render::Rect& bar : bars) {
                const SDL_Rect rect{bar.x, bar.y, bar.w, bar.h};
                const std::uint8_t* first = backdrop->bytes.data() +
                                            static_cast<std::size_t>(bar.y) * backdrop->pitch() +
                                            static_cast<std::size_t>(bar.x) * 4;
                if (!SDL_UpdateTexture(backdrop_texture, &rect, first, static_cast<int>(backdrop->pitch()))) {
                    detail::warn_sdl_error("SDL_UpdateTexture", std::format("backdrop {}x{}", out_w, out_h));
                    return false;
                }
            }
            backdrop_uploaded = backdrop_generation;
            backdrop_valid = true;
        }
        // Only the bars: the opaque canvas covers the rest.
        for (const render::Rect& bar : bars) {
            const SDL_FRect r{static_cast<float>(bar.x), static_cast<float>(bar.y), static_cast<float>(bar.w),
                              static_cast<float>(bar.h)};
            if (!SDL_RenderTexture(renderer, backdrop_texture, &r, &r)) {
                detail::warn_sdl_error("SDL_RenderTexture", "backdrop");
            }
        }
        return true;
    }

    // Draws the pointer sprite (alpha blended) at its window position; a sprite with a wrong byte count is skipped.
    void draw_pointer() {
        if (pointer == nullptr || pointer->size.w <= 0 || pointer->size.h <= 0 ||
            pointer->bytes.size() != pointer->pitch() * static_cast<std::size_t>(pointer->size.h)) {
            return;
        }
        if (pointer_texture == nullptr || pointer_size != pointer->size) {
            if (pointer_texture != nullptr) {
                SDL_DestroyTexture(pointer_texture);
            }
            pointer_texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC,
                                                pointer->size.w, pointer->size.h);
            pointer_valid = false;
            if (pointer_texture == nullptr) {
                detail::warn_sdl_error("SDL_CreateTexture",
                                       std::format("pointer {}x{}", pointer->size.w, pointer->size.h));
                return;
            }
            pointer_size = pointer->size;
            if (!SDL_SetTextureBlendMode(pointer_texture, SDL_BLENDMODE_BLEND) ||
                !SDL_SetTextureScaleMode(pointer_texture, SDL_SCALEMODE_NEAREST)) {
                detail::warn_sdl_error("SDL_SetTexture*Mode", "pointer");
            }
        }
        if (!pointer_valid || pointer_uploaded != pointer_generation) {
            if (!SDL_UpdateTexture(pointer_texture, nullptr, pointer->bytes.data(),
                                   static_cast<int>(pointer->pitch()))) {
                detail::warn_sdl_error("SDL_UpdateTexture", "pointer");
                return;
            }
            pointer_uploaded = pointer_generation;
            pointer_valid = true;
        }
        const SDL_FRect dst{static_cast<float>(pointer_pos.x), static_cast<float>(pointer_pos.y),
                            static_cast<float>(pointer->size.w), static_cast<float>(pointer->size.h)};
        if (!SDL_RenderTexture(renderer, pointer_texture, nullptr, &dst)) {
            detail::warn_sdl_error("SDL_RenderTexture", "pointer");
        }
    }

    [[nodiscard]] float density() const {
        const float d = SDL_GetWindowPixelDensity(window);
        return d > 0.0F ? d : 1.0F;
    }
};

Window::Window(const WindowOptions& options) : impl_(std::make_unique<Impl>()) {
    OA4_LOG_SCOPE("Window::Window", "title={} size={}x{} fullscreen={} vsync={}", options.title, options.size.w,
                  options.size.h, options.fullscreen, options.vsync);
    const render::Size size = (options.size.w > 0 && options.size.h > 0) ? options.size : automatic_window_size();
    SDL_WindowFlags flags = SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (options.resizable) {
        flags |= SDL_WINDOW_RESIZABLE;
    }
    if (options.fullscreen) {
        flags |= SDL_WINDOW_FULLSCREEN;
    }
    impl_->window = SDL_CreateWindow(options.title.c_str(), size.w, size.h, flags);
    if (impl_->window == nullptr) {
        detail::throw_sdl_error("SDL_CreateWindow", std::format("title='{}' size={}x{} flags=0x{:x}", options.title,
                                                                size.w, size.h, static_cast<std::uint64_t>(flags)));
    }
    if (!options.icon.bytes.empty()) {
        set_window_icon(impl_->window, options.icon);
    }
    impl_->renderer = SDL_CreateRenderer(impl_->window, nullptr);
    if (impl_->renderer == nullptr) {
        detail::throw_sdl_error("SDL_CreateRenderer",
                                std::format("window={}x{} SDL_RENDER_DRIVER={}", size.w, size.h,
                                            text_or(SDL_GetHint(SDL_HINT_RENDER_DRIVER), "(auto)")));
    }
    impl_->info.name = text_or(SDL_GetRendererName(impl_->renderer), "?");
    impl_->info.max_texture_size = static_cast<std::int32_t>(SDL_GetNumberProperty(
        SDL_GetRendererProperties(impl_->renderer), SDL_PROP_RENDERER_MAX_TEXTURE_SIZE_NUMBER, 0));
    set_vsync(options.vsync);

    if (options.imgui) {
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        impl_->imgui_context = true;
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;  // no imgui.ini in the working directory
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        const float scale = display_scale();
        ImGui::StyleColorsDark();
        impl_->base_style = ImGui::GetStyle();
        set_ui_scale(scale);
        impl_->imgui_platform = ImGui_ImplSDL3_InitForSDLRenderer(impl_->window, impl_->renderer);
        if (!impl_->imgui_platform) {
            detail::throw_sdl_error("ImGui_ImplSDL3_InitForSDLRenderer", std::format("renderer={}", impl_->info.name));
        }
        impl_->imgui_renderer = ImGui_ImplSDLRenderer3_Init(impl_->renderer);
        if (!impl_->imgui_renderer) {
            detail::throw_sdl_error("ImGui_ImplSDLRenderer3_Init", std::format("renderer={}", impl_->info.name));
        }
        impl_->imgui = true;
    }

    const render::Size px = pixel_size();
    OA4_LOG_INFO("platform",
                 "window {}x{} points, {}x{} pixels (density {:.2f}, display scale {:.2f}), renderer '{}' "
                 "(max texture {}, vsync {}), imgui {}",
                 size.w, size.h, px.w, px.h, pixel_density(), display_scale(), impl_->info.name,
                 impl_->info.max_texture_size, impl_->info.vsync ? "on" : "off", options.imgui ? IMGUI_VERSION : "off");
}

Window::~Window() = default;

std::optional<Event> Window::poll_event() {
    SDL_Event e{};
    while (SDL_PollEvent(&e)) {
        if (impl_->imgui) {
            ImGui_ImplSDL3_ProcessEvent(&e);
        }
        const float d = impl_->density();
        switch (e.type) {
            case SDL_EVENT_QUIT:
            case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                return QuitEvent{};
            case SDL_EVENT_KEY_DOWN:
            case SDL_EVENT_KEY_UP:
                return KeyEvent{.down = e.key.down,
                                .repeat = e.key.repeat,
                                .scancode = static_cast<Scancode>(e.key.scancode),
                                .keycode = static_cast<Keycode>(e.key.key),
                                .mods = translate_mods(e.key.mod)};
            case SDL_EVENT_TEXT_INPUT:
                return TextInputEvent{.text = std::string{text_or(e.text.text, "")}};
            case SDL_EVENT_MOUSE_MOTION: {
                // Relative mode: xrel/yrel are raw device counts; otherwise they are window points.
                const bool relative = SDL_GetWindowRelativeMouseMode(impl_->window);
                const float rel_scale = relative ? 1.0F : d;
                return MouseMotionEvent{.x = e.motion.x * d,
                                        .y = e.motion.y * d,
                                        .dx = e.motion.xrel * rel_scale,
                                        .dy = e.motion.yrel * rel_scale};
            }
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
            case SDL_EVENT_MOUSE_BUTTON_UP:
                if (e.button.button < 1 || e.button.button > 5) {
                    continue;
                }
                return MouseButtonEvent{.down = e.button.down,
                                        .button = static_cast<MouseButton>(e.button.button),
                                        .clicks = e.button.clicks,
                                        .x = e.button.x * d,
                                        .y = e.button.y * d};
            case SDL_EVENT_MOUSE_WHEEL: {
                const float flip = e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0F : 1.0F;
                return MouseWheelEvent{
                    .dx = e.wheel.x * flip, .dy = e.wheel.y * flip, .x = e.wheel.mouse_x * d, .y = e.wheel.mouse_y * d};
            }
            case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
                return WindowEvent{.kind = WindowEvent::Kind::resized, .w = e.window.data1, .h = e.window.data2};
            case SDL_EVENT_WINDOW_FOCUS_GAINED:
                return WindowEvent{.kind = WindowEvent::Kind::focus_gained};
            case SDL_EVENT_WINDOW_FOCUS_LOST:
                return WindowEvent{.kind = WindowEvent::Kind::focus_lost};
            case SDL_EVENT_WINDOW_MINIMIZED:
                return WindowEvent{.kind = WindowEvent::Kind::minimized};
            case SDL_EVENT_WINDOW_RESTORED:
                return WindowEvent{.kind = WindowEvent::Kind::restored};
            case SDL_EVENT_WINDOW_MOUSE_ENTER:
                return WindowEvent{.kind = WindowEvent::Kind::mouse_entered};
            case SDL_EVENT_WINDOW_MOUSE_LEAVE:
                return WindowEvent{.kind = WindowEvent::Kind::mouse_left};
            default:
                break;  // not needed (yet): keep polling
        }
    }
    return std::nullopt;
}

render::Size Window::pixel_size() const {
    int w = 0;
    int h = 0;
    if (!SDL_GetCurrentRenderOutputSize(impl_->renderer, &w, &h)) {
        detail::warn_sdl_error("SDL_GetCurrentRenderOutputSize", impl_->info.name);
        return {};
    }
    return {w, h};
}

render::Size Window::size() const {
    int w = 0;
    int h = 0;
    if (!SDL_GetWindowSize(impl_->window, &w, &h)) {
        detail::warn_sdl_error("SDL_GetWindowSize", "");
    }
    return {w, h};
}

float Window::pixel_density() const {
    return impl_->density();
}

void Window::set_ui_scale(float scale) {
    if (!impl_->imgui_context) {
        return;
    }
    scale = std::clamp(scale, 0.5F, 4.0F);
    ImGuiStyle& style = ImGui::GetStyle();
    style = impl_->base_style;
    style.ScaleAllSizes(scale);
    style.FontScaleDpi = scale;
    impl_->ui_scale = scale;
    OA4_LOG_DEBUG("platform", "ImGui scale {:.2f}", scale);
}

float Window::ui_scale() const {
    return impl_->ui_scale;
}

float Window::display_scale() const {
    const float s = SDL_GetWindowDisplayScale(impl_->window);
    return s > 0.0F ? s : 1.0F;
}

int Window::display_height_px() const {
    const SDL_DisplayID id = SDL_GetDisplayForWindow(impl_->window);
    const SDL_DisplayMode* mode = id != 0 ? SDL_GetDesktopDisplayMode(id) : nullptr;
    if (mode == nullptr || mode->h <= 0) {
        return 0;
    }
    return static_cast<int>(std::lround(static_cast<float>(mode->h) * std::max(mode->pixel_density, 1.0F)));
}

bool Window::set_relative_mouse(bool enabled) {
    if (!SDL_SetWindowRelativeMouseMode(impl_->window, enabled)) {
        detail::warn_sdl_error("SDL_SetWindowRelativeMouseMode", enabled ? "on" : "off");
        return false;
    }
    OA4_LOG_DEBUG("platform", "relative mouse mode {}", enabled ? "on" : "off");
    return true;
}

bool Window::set_mouse_grab(bool enabled) {
    if (!SDL_SetWindowMouseGrab(impl_->window, enabled)) {
        detail::warn_sdl_error("SDL_SetWindowMouseGrab", enabled ? "on" : "off");
        return false;
    }
    OA4_LOG_DEBUG("platform", "mouse grab {}", enabled ? "on" : "off");
    return true;
}

bool Window::relative_mouse() const {
    return SDL_GetWindowRelativeMouseMode(impl_->window);
}

void Window::set_system_cursor_visible(bool visible) {
    impl_->cursor_hidden = !visible;
    if (visible == SDL_CursorVisible()) {
        return;
    }
    if (!(visible ? SDL_ShowCursor() : SDL_HideCursor())) {
        detail::warn_sdl_error(visible ? "SDL_ShowCursor" : "SDL_HideCursor", "");
    }
}

bool Window::set_vsync(bool enabled) {
    const int interval = enabled ? 1 : SDL_RENDERER_VSYNC_DISABLED;
    if (!SDL_SetRenderVSync(impl_->renderer, interval)) {
        detail::warn_sdl_error("SDL_SetRenderVSync",
                               std::format("interval={} renderer={}", interval, impl_->info.name));
    }
    int actual = 0;
    impl_->info.vsync = SDL_GetRenderVSync(impl_->renderer, &actual) && actual != 0;
    return impl_->info.vsync == enabled;
}

void Window::set_fullscreen(bool enabled) {
    if (!SDL_SetWindowFullscreen(impl_->window, enabled)) {
        detail::warn_sdl_error("SDL_SetWindowFullscreen", enabled ? "on" : "off");
    }
}

bool Window::fullscreen() const {
    return (SDL_GetWindowFlags(impl_->window) & SDL_WINDOW_FULLSCREEN) != 0;
}

std::vector<render::Size> Window::fullscreen_modes() const {
    std::vector<render::Size> out;
    const SDL_DisplayID id = SDL_GetDisplayForWindow(impl_->window);
    int count = 0;
    SDL_DisplayMode** modes = id != 0 ? SDL_GetFullscreenDisplayModes(id, &count) : nullptr;
    if (modes == nullptr) {
        OA4_LOG_DEBUG("platform", "no fullscreen display modes: {}", text_or(SDL_GetError(), ""));
        return out;
    }
    for (int i = 0; i < count; ++i) {
        const SDL_DisplayMode& m = *modes[i];
        const float density = std::max(m.pixel_density, 1.0F);
        const render::Size px{static_cast<std::int32_t>(std::lround(static_cast<float>(m.w) * density)),
                              static_cast<std::int32_t>(std::lround(static_cast<float>(m.h) * density))};
        if (px.w > 0 && px.h > 0 && std::ranges::find(out, px) == out.end()) {
            out.push_back(px);
        }
    }
    SDL_free(static_cast<void*>(modes));
    std::ranges::sort(out, [](render::Size a, render::Size b) { return a.w != b.w ? a.w > b.w : a.h > b.h; });
    return out;
}

render::Size Window::usable_display_size() const {
    const SDL_DisplayID id = SDL_GetDisplayForWindow(impl_->window);
    SDL_Rect usable{};
    if (id == 0 || !SDL_GetDisplayUsableBounds(id, &usable) || usable.w <= 0 || usable.h <= 0) {
        return {};
    }
    const float density = std::max(impl_->density(), 1.0F);
    return {static_cast<std::int32_t>(std::lround(static_cast<float>(usable.w) * density)),
            static_cast<std::int32_t>(std::lround(static_cast<float>(usable.h) * density))};
}

bool Window::set_fullscreen_mode(render::Size pixels) {
    if (pixels.w <= 0 || pixels.h <= 0) {
        if (!SDL_SetWindowFullscreenMode(impl_->window, nullptr)) {
            detail::warn_sdl_error("SDL_SetWindowFullscreenMode", "desktop");
            return false;
        }
        return true;
    }
    const SDL_DisplayID id = SDL_GetDisplayForWindow(impl_->window);
    SDL_DisplayMode mode{};
    if (id == 0 || !SDL_GetClosestFullscreenDisplayMode(id, pixels.w, pixels.h, 0.0F, true, &mode)) {
        detail::warn_sdl_error("SDL_GetClosestFullscreenDisplayMode", std::format("{}x{}", pixels.w, pixels.h));
        static_cast<void>(SDL_SetWindowFullscreenMode(impl_->window, nullptr));
        return false;
    }
    if (!SDL_SetWindowFullscreenMode(impl_->window, &mode)) {
        detail::warn_sdl_error("SDL_SetWindowFullscreenMode", std::format("{}x{}", mode.w, mode.h));
        return false;
    }
    OA4_LOG_INFO("platform", "fullscreen display mode {}x{} (density {:.2f}, {:.0f} Hz) for {}x{}", mode.w, mode.h,
                 mode.pixel_density, mode.refresh_rate, pixels.w, pixels.h);
    return true;
}

void Window::set_pixel_size(render::Size pixels) {
    if (pixels.w <= 0 || pixels.h <= 0) {
        return;
    }
    const float density = std::max(impl_->density(), 1.0F);
    const int w = static_cast<int>(std::lround(static_cast<float>(pixels.w) / density));
    const int h = static_cast<int>(std::lround(static_cast<float>(pixels.h) / density));
    if (!SDL_SetWindowSize(impl_->window, w, h)) {
        detail::warn_sdl_error("SDL_SetWindowSize", std::format("{}x{}", w, h));
        return;
    }
    if (!SDL_SetWindowPosition(impl_->window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED)) {
        detail::warn_sdl_error("SDL_SetWindowPosition", "centred");
    }
    OA4_LOG_INFO("platform", "window size {}x{} points for {}x{} pixels", w, h, pixels.w, pixels.h);
}

void Window::set_title(std::string_view title) {
    const std::string text{title};
    if (!SDL_SetWindowTitle(impl_->window, text.c_str())) {
        detail::warn_sdl_error("SDL_SetWindowTitle", text);
    }
}

void Window::set_text_input(bool enabled) {
    const bool ok = enabled ? SDL_StartTextInput(impl_->window) : SDL_StopTextInput(impl_->window);
    if (!ok) {
        detail::warn_sdl_error(enabled ? "SDL_StartTextInput" : "SDL_StopTextInput", "");
    }
}

const RendererInfo& Window::renderer_info() const noexcept {
    return impl_->info;
}

void* Window::native_handle() const noexcept {
    return impl_->window;
}

void Window::begin_ui_frame() {
    if (!impl_->imgui) {
        return;
    }
    ImGui_ImplSDLRenderer3_NewFrame();
    ImGui_ImplSDL3_NewFrame();  // also shows the OS pointer again (cursor shape update)
    if (impl_->cursor_hidden && SDL_CursorVisible() && !SDL_HideCursor()) {
        detail::warn_sdl_error("SDL_HideCursor", "after the ImGui frame start");
    }
    ImGui::NewFrame();
    impl_->imgui_frame = true;
}

bool Window::ui_wants_mouse() const {
    return impl_->imgui && ImGui::GetIO().WantCaptureMouse;
}

bool Window::ui_wants_keyboard() const {
    return impl_->imgui && ImGui::GetIO().WantCaptureKeyboard;
}

void Window::set_backdrop(const render::Rgba32Image* image, std::uint64_t generation) {
    if (image == nullptr && impl_->backdrop_texture != nullptr) {
        // Not needed until the next title screen: free the (window-sized) texture.
        SDL_DestroyTexture(impl_->backdrop_texture);
        impl_->backdrop_texture = nullptr;
        impl_->backdrop_valid = false;
        OA4_LOG_DEBUG("platform", "backdrop texture released");
    }
    impl_->backdrop = image;
    impl_->backdrop_generation = generation;
}

void Window::set_pointer_overlay(const render::Rgba32Image* sprite, std::uint64_t generation, render::Point top_left) {
    if (sprite == nullptr && impl_->pointer_texture != nullptr) {
        SDL_DestroyTexture(impl_->pointer_texture);
        impl_->pointer_texture = nullptr;
        impl_->pointer_valid = false;
    }
    impl_->pointer = sprite;
    impl_->pointer_generation = generation;
    impl_->pointer_pos = top_left;
}

void Window::grab_next_frame(std::function<void(const render::Rgba32Image&)> sink) {
    impl_->grab = std::move(sink);
}

void Window::present(const render::Rgba32Image& canvas, const render::Presentation& where,
                     const std::vector<render::Rect>* changed) {
    SDL_Renderer* r = impl_->renderer;
    // The opaque canvas covers the whole output when there are no bars around it: clearing first only costs a
    // full-screen fill (several ms at 4K on the software renderer) and changes no pixel.
    int out_w = 0;
    int out_h = 0;
    const bool has_canvas = canvas.size.w > 0 && canvas.size.h > 0 && !where.dest.empty();
    const bool covers = has_canvas && SDL_GetCurrentRenderOutputSize(r, &out_w, &out_h) && where.dest.x <= 0 &&
                        where.dest.y <= 0 && where.dest.x + where.dest.w >= out_w &&
                        where.dest.y + where.dest.h >= out_h;
    // Bars: the backdrop where one is set (title edge fill), else black.
    if (!covers && !(has_canvas && out_w > 0 && impl_->draw_backdrop(where.dest, out_w, out_h)) &&
        (!SDL_SetRenderDrawColor(r, 0, 0, 0, SDL_ALPHA_OPAQUE) || !SDL_RenderClear(r))) {
        detail::warn_sdl_error("SDL_RenderClear", impl_->info.name);
    }
    if (canvas.size.w > 0 && canvas.size.h > 0 && !where.dest.empty()) {
        if (canvas.bytes.size() != canvas.pitch() * static_cast<std::size_t>(canvas.size.h)) {
            OA4_LOG_ERROR("platform", "canvas {}x{} has {} bytes, expected {}", canvas.size.w, canvas.size.h,
                          canvas.bytes.size(), canvas.pitch() * static_cast<std::size_t>(canvas.size.h));
            throw PlatformError("present", "", "canvas byte count does not match its size");
        }
        impl_->ensure_texture(canvas.size, where.smooth);
        if (changed != nullptr && impl_->uploaded == &canvas) {
            // Only the changed parts of the image the texture already holds.
            const render::Rect all{0, 0, canvas.size.w, canvas.size.h};
            for (const render::Rect& c : *changed) {
                const render::Rect part = render::intersect(c, all);
                if (part.empty()) {
                    continue;
                }
                const SDL_Rect rect{part.x, part.y, part.w, part.h};
                const std::uint8_t* first = canvas.bytes.data() + static_cast<std::size_t>(part.y) * canvas.pitch() +
                                            static_cast<std::size_t>(part.x) * 4;
                if (!SDL_UpdateTexture(impl_->texture, &rect, first, static_cast<int>(canvas.pitch()))) {
                    detail::throw_sdl_error("SDL_UpdateTexture",
                                            std::format("part {},{} {}x{} of {}x{}", part.x, part.y, part.w, part.h,
                                                        canvas.size.w, canvas.size.h));
                }
            }
        } else if (!SDL_UpdateTexture(impl_->texture, nullptr, canvas.bytes.data(), static_cast<int>(canvas.pitch()))) {
            detail::throw_sdl_error("SDL_UpdateTexture",
                                    std::format("{}x{} pitch {}", canvas.size.w, canvas.size.h, canvas.pitch()));
        }
        // A caller that passes `changed` keeps drawing into this image; any other present uploads in full.
        impl_->uploaded = changed != nullptr ? &canvas : nullptr;
        const SDL_FRect dst{static_cast<float>(where.dest.x), static_cast<float>(where.dest.y),
                            static_cast<float>(where.dest.w), static_cast<float>(where.dest.h)};
        if (!SDL_RenderTexture(r, impl_->texture, nullptr, &dst)) {
            detail::warn_sdl_error("SDL_RenderTexture", std::format("dest {},{} {}x{}", where.dest.x, where.dest.y,
                                                                    where.dest.w, where.dest.h));
        }
    }
    impl_->draw_pointer();
    if (impl_->imgui_frame) {
        ImGui::Render();
        // ImGui works in points; the renderer in pixels.
        const ImGuiIO& io = ImGui::GetIO();
        SDL_SetRenderScale(r, io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
        ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), r);
        SDL_SetRenderScale(r, 1.0F, 1.0F);
        impl_->imgui_frame = false;
    }
    if (impl_->grab) {
        auto sink = std::move(impl_->grab);
        impl_->grab = nullptr;
        SDL_Surface* surf = SDL_RenderReadPixels(r, nullptr);
        if (surf == nullptr) {
            detail::warn_sdl_error("SDL_RenderReadPixels", impl_->info.name);
        } else {
            SDL_Surface* rgba = SDL_ConvertSurface(surf, SDL_PIXELFORMAT_RGBA32);
            SDL_DestroySurface(surf);
            if (rgba != nullptr) {
                render::Rgba32Image img;
                img.size = {rgba->w, rgba->h};
                img.bytes.resize(img.pitch() * static_cast<std::size_t>(rgba->h));
                for (int y = 0; y < rgba->h; ++y) {
                    std::memcpy(img.bytes.data() + static_cast<std::size_t>(y) * img.pitch(),
                                static_cast<const std::uint8_t*>(rgba->pixels) +
                                    static_cast<std::size_t>(y) * static_cast<std::size_t>(rgba->pitch),
                                img.pitch());
                }
                SDL_DestroySurface(rgba);
                sink(img);
            }
        }
    }
    if (!SDL_RenderPresent(r)) {
        detail::warn_sdl_error("SDL_RenderPresent", impl_->info.name);
    }
}

}  // namespace oa4::platform
