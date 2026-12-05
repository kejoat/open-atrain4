#include "oa4/platform/window.hpp"

#include <SDL3/SDL.h>
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlrenderer3.h>

#include <algorithm>
#include <format>
#include <vector>

#include "oa4/core/log.hpp"
#include "sdl_error.hpp"

namespace oa4::platform {

static_assert(keys::escape == SDLK_ESCAPE);
static_assert(keys::enter == SDLK_RETURN);
static_assert(keys::space == SDLK_SPACE);
static_assert(keys::f11 == SDLK_F11);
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
    bool texture_blend = false;
    struct LayerTexture {
        SDL_Texture* texture = nullptr;
        render::Size size{};
        std::uint64_t version = 0;
        bool blend = false;
    };
    std::vector<LayerTexture> layers;  // UnderLayer textures by position
    bool imgui = false;                // context + both backends ready
    bool imgui_context = false;        // partial set-up, for cleanup after a failed init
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
        for (LayerTexture& l : layers) {
            if (l.texture != nullptr) {
                SDL_DestroyTexture(l.texture);
            }
        }
        layers.clear();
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
            texture_blend = false;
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

    // The canvas blends over under-layers (HD art) and is copied otherwise.
    void set_canvas_blend(bool blend) {
        if (texture != nullptr && texture_blend != blend) {
            if (!SDL_SetTextureBlendMode(texture, blend ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE)) {
                detail::warn_sdl_error("SDL_SetTextureBlendMode", blend ? "blend" : "none");
            }
            texture_blend = blend;
        }
    }

    // Uploads (when its version or size changed) and draws one under-layer.
    void draw_layer(std::size_t slot, const UnderLayer& layer) {
        if (layer.image == nullptr || layer.image->size.w <= 0 || layer.image->size.h <= 0 || layer.dest.empty() ||
            layer.clip.empty()) {
            return;
        }
        const render::Rgba32Image& img = *layer.image;
        if (img.bytes.size() != img.pitch() * static_cast<std::size_t>(img.size.h)) {
            OA4_LOG_ERROR("platform", "layer {}: image {}x{} has {} bytes", slot, img.size.w, img.size.h,
                          img.bytes.size());
            return;
        }
        if (layers.size() <= slot) {
            layers.resize(slot + 1);
        }
        LayerTexture& t = layers[slot];
        bool upload = t.version != layer.version;
        if (t.texture == nullptr || t.size != img.size) {
            if (t.texture != nullptr) {
                SDL_DestroyTexture(t.texture);
            }
            t.texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, img.size.w,
                                          img.size.h);
            if (t.texture == nullptr) {
                detail::warn_sdl_error("SDL_CreateTexture", std::format("HD layer {} {}x{} renderer={}", slot,
                                                                        img.size.w, img.size.h, info.name));
                return;
            }
            if (!SDL_SetTextureScaleMode(t.texture, SDL_SCALEMODE_NEAREST)) {
                detail::warn_sdl_error("SDL_SetTextureScaleMode", "nearest");
            }
            t.size = img.size;
            t.blend = !layer.blend;  // force the blend mode below
            upload = true;
            OA4_LOG_DEBUG("platform", "HD layer texture {} {}x{} created", slot, img.size.w, img.size.h);
        }
        if (t.blend != layer.blend) {
            if (!SDL_SetTextureBlendMode(t.texture, layer.blend ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE)) {
                detail::warn_sdl_error("SDL_SetTextureBlendMode", "layer");
            }
            t.blend = layer.blend;
        }
        if (upload) {
            if (!SDL_UpdateTexture(t.texture, nullptr, img.bytes.data(), static_cast<int>(img.pitch()))) {
                detail::warn_sdl_error("SDL_UpdateTexture",
                                       std::format("HD layer {} {}x{}", slot, img.size.w, img.size.h));
                return;
            }
            t.version = layer.version;
        }
        const SDL_Rect clip{layer.clip.x, layer.clip.y, layer.clip.w, layer.clip.h};
        if (!SDL_SetRenderClipRect(renderer, &clip)) {
            detail::warn_sdl_error("SDL_SetRenderClipRect", "layer");
        }
        const SDL_FRect dst{static_cast<float>(layer.dest.x), static_cast<float>(layer.dest.y),
                            static_cast<float>(layer.dest.w), static_cast<float>(layer.dest.h)};
        if (!SDL_RenderTexture(renderer, t.texture, nullptr, &dst)) {
            detail::warn_sdl_error("SDL_RenderTexture", std::format("HD layer {}", slot));
        }
        SDL_SetRenderClipRect(renderer, nullptr);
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

bool Window::set_relative_mouse(bool enabled) {
    if (!SDL_SetWindowRelativeMouseMode(impl_->window, enabled)) {
        detail::warn_sdl_error("SDL_SetWindowRelativeMouseMode", enabled ? "on" : "off");
        return false;
    }
    OA4_LOG_DEBUG("platform", "relative mouse mode {}", enabled ? "on" : "off");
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

void Window::present(const render::Rgba32Image& canvas, const render::Presentation& where,
                     std::span<const UnderLayer> under) {
    SDL_Renderer* r = impl_->renderer;
    // The opaque canvas covers the whole output when there are no bars around it: clearing first only costs a
    // full-screen fill (several ms at 4K on the software renderer) and changes no pixel.
    int out_w = 0;
    int out_h = 0;
    const bool has_canvas = canvas.size.w > 0 && canvas.size.h > 0 && !where.dest.empty();
    const bool covers = has_canvas && SDL_GetCurrentRenderOutputSize(r, &out_w, &out_h) && where.dest.x <= 0 &&
                        where.dest.y <= 0 && where.dest.x + where.dest.w >= out_w &&
                        where.dest.y + where.dest.h >= out_h;
    if (!covers && (!SDL_SetRenderDrawColor(r, 0, 0, 0, SDL_ALPHA_OPAQUE) || !SDL_RenderClear(r))) {
        detail::warn_sdl_error("SDL_RenderClear", impl_->info.name);
    }
    if (canvas.size.w > 0 && canvas.size.h > 0 && !where.dest.empty()) {
        if (canvas.bytes.size() != canvas.pitch() * static_cast<std::size_t>(canvas.size.h)) {
            OA4_LOG_ERROR("platform", "canvas {}x{} has {} bytes, expected {}", canvas.size.w, canvas.size.h,
                          canvas.bytes.size(), canvas.pitch() * static_cast<std::size_t>(canvas.size.h));
            throw PlatformError("present", "", "canvas byte count does not match its size");
        }
        impl_->ensure_texture(canvas.size, where.smooth);
        for (std::size_t i = 0; i < under.size(); ++i) {
            impl_->draw_layer(i, under[i]);
        }
        impl_->set_canvas_blend(!under.empty());
        if (!SDL_UpdateTexture(impl_->texture, nullptr, canvas.bytes.data(), static_cast<int>(canvas.pitch()))) {
            detail::throw_sdl_error("SDL_UpdateTexture",
                                    std::format("{}x{} pitch {}", canvas.size.w, canvas.size.h, canvas.pitch()));
        }
        const SDL_FRect dst{static_cast<float>(where.dest.x), static_cast<float>(where.dest.y),
                            static_cast<float>(where.dest.w), static_cast<float>(where.dest.h)};
        if (!SDL_RenderTexture(r, impl_->texture, nullptr, &dst)) {
            detail::warn_sdl_error("SDL_RenderTexture", std::format("dest {},{} {}x{}", where.dest.x, where.dest.y,
                                                                    where.dest.w, where.dest.h));
        }
    }
    if (impl_->imgui_frame) {
        ImGui::Render();
        // ImGui works in points; the renderer in pixels.
        const ImGuiIO& io = ImGui::GetIO();
        SDL_SetRenderScale(r, io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
        ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), r);
        SDL_SetRenderScale(r, 1.0F, 1.0F);
        impl_->imgui_frame = false;
    }
    if (!SDL_RenderPresent(r)) {
        detail::warn_sdl_error("SDL_RenderPresent", impl_->info.name);
    }
}

}  // namespace oa4::platform
