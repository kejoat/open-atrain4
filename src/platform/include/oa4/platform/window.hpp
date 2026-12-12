#pragma once
// The game window: SDL window + SDL_Renderer + one streaming texture for the RGBA canvas + Dear ImGui overlay
// (tool UIs only, ADR 0001). Presentation: the canvas is drawn at the rectangle computed by
// render::compute_presentation() (whole-number factor, nearest neighbour, centred, black bars or a backdrop picture),
// ImGui on top.
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/formats/palette.hpp"
#include "oa4/platform/events.hpp"
#include "oa4/render/display_effects.hpp"
#include "oa4/render/framebuffer.hpp"
#include "oa4/render/geometry.hpp"
#include "oa4/render/hd_canvas.hpp"
#include "oa4/render/scaling.hpp"

namespace oa4::platform {

// Which SDL render driver the window asks for (start parameter --renderer, #406).
//   automatic   today's choice (SDL's default order); the GPU driver first only when a display effect is requested,
//               and always with a silent fallback (see kAutoPrefersGpu in window.cpp for the planned default)
//   gpu         SDL's "gpu" driver (Direct3D 12 / Vulkan / Metal) with the effect shaders; falls back like automatic
//   compatible  SDL's default order, never the GPU driver
//   software    the software renderer
enum class RendererChoice : std::uint8_t { automatic, gpu, compatible, software };

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct WindowOptions {
    std::string title = "OpenA4";
    // Size in window coordinates (points). 0 = automatic: the largest multiple of 640x480 that fits into 90% of
    // the primary display's usable area.
    render::Size size{};
    bool resizable = true;
    bool fullscreen = false;  // borderless desktop fullscreen
    bool vsync = true;
    bool imgui = true;  // set up Dear ImGui (needed for begin_ui_frame)
    RendererChoice renderer = RendererChoice::automatic;
    bool want_effects = false;  // a display effect is requested: automatic tries the GPU driver
    bool gpu_palette = true;    // on the GPU renderer the palette lookup runs in a shader (#25); false = CPU
    bool hidden = false;        // never shown (GPU read-back screenshots without a visible window)
    // Title-bar and task-switcher icon; empty = none. On Windows leave it empty: SDL's window class already loads the
    // executable's icon resource, which holds a hand-made image per size.
    render::Rgba32Image icon{};
};
// NOLINTEND(readability-redundant-member-init)

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct RendererInfo {
    std::string name{};  // SDL render driver: "direct3d11", "opengl", "vulkan", "gpu", "software", ...
    std::int32_t max_texture_size = 0;
    bool vsync = false;
    // The GPU render driver is in use ("gpu") and the effect shaders were created: set_display_effect can work.
    bool gpu_effects = false;
    std::string gpu_driver{};  // behind "gpu": "direct3d12", "vulkan", "metal"
    // present_indexed does the palette lookup in a shader (#25); false = it converts on the CPU like before.
    bool gpu_palette = false;
};

// An 8-bit frame with its palettes, for Window::present_indexed: the same data render::to_rgba32 takes.
struct IndexedFrame {
    const render::Framebuffer8* pixels = nullptr;
    const formats::Palette* base = nullptr;
    std::span<const render::PaletteRegion> regions{};
    // Only this part of the canvas (empty = all), enlarged by the whole number `prescale` with nearest neighbour: the
    // same as render::crop_scaled on the converted frame (the focus view, #461). The regions stay in canvas pixels. The
    // Presentation's logical size is then crop * prescale.
    render::Rect crop{};
    std::int32_t prescale = 1;
};

// The HD map layer of a window picture, recoloured on the GPU (#454). The HD canvas planes are uploaded (only what
// changed) and a shader applies `palette` and the anchor formula of `reference` exactly as render::to_rgba32 does.
struct HdGpuMap {
    const render::HdCanvas* canvas = nullptr;
    const formats::Palette* palette = nullptr;    // the palette shown now
    const formats::Palette* reference = nullptr;  // the palette the true colours were anchored to
    std::uint64_t version = 0;                    // changes with every new picture of the canvas
    // The version the previous frame handed over: `changed` is relative to it. A window that does not hold that
    // version (new texture, a frame that did not go through here) uploads everything.
    std::uint64_t base_version = 0;
    bool full = true;                       // upload everything (the view moved, a new canvas)
    std::span<const render::Rect> changed;  // HD rectangles that changed since base_version (when !full)
    render::Rect view{};                    // the map view on the canvas, canvas pixels
    std::int32_t px = 1;                    // window pixels per HD pixel
};

// The HD picture layer as palette-independent planes, recoloured on the GPU (#463): a palette change (fade, night) only
// changes the palette table, the planes are uploaded when the layer's tags change. Per layer pixel: the palette index,
// and a 32-bit value with the true colour (low 24 bits, formats::pack_true_colour) and the selector byte in the top
// byte: 0 = transparent; else 0x80 | 0x40 (window palette applies) | 0x20 (true colour) | reference palette (0..31).
struct HdGpuPictures {
    render::Size size{};  // layer pixels
    std::span<const std::uint8_t> indices;
    std::span<const std::uint32_t> colours;
    std::uint64_t version = 0;
    std::uint64_t base_version = 0;  // `changed` is relative to this version
    bool full = true;                // upload everything
    render::Rect changed{};          // layer pixels changed since base_version (when !full; empty = nothing)
    const formats::Palette* base = nullptr;
    const formats::Palette* window = nullptr;               // null: no window palette in this frame
    std::span<const formats::Palette* const> references{};  // up to 32, the selector's reference index points here
};

// A window picture made of layers on the GPU (#454): black, the HD map (recoloured by a shader), the picture layer
// (RGBA with alpha 0 where it has nothing) and the canvas over it (alpha 0 where a layer shows), each drawn nearest
// neighbour at a whole-number scale. The same picture HdComposer::flatten makes on the CPU.
struct HdGpuFrame {
    HdGpuMap map{};
    const render::Rgba32Image* pictures = nullptr;  // null: no picture layer
    // The picture layer as planes (needs gpu_hd_pictures_ready()); when set, `pictures` is not used except by fallback.
    const HdGpuPictures* picture_planes = nullptr;
    std::uint64_t pictures_version = 0;
    std::int32_t picture_px = 1;  // window pixels per picture-layer pixel
    // What changed since `pictures_base_version` (picture-layer pixels); a window that holds another version, or a new
    // layer image, uploads it whole.
    std::uint64_t pictures_base_version = 0;
    bool pictures_full = true;
    render::Rect pictures_changed{};
    const render::Rgba32Image* canvas = nullptr;  // the canvas in RGBA
    std::int32_t scale = 1;                       // window pixels per canvas pixel; the picture is canvas * scale
    // The CPU window picture of this frame, asked for when a GPU call fails (HdComposer::flatten); never
    // null-returning.
    std::function<const render::Rgba32Image&()> fallback;
};

// What became of the requested display effect (log line and tests).
struct EffectStatus {
    bool requested = false;
    bool active = false;  // drawn now
    bool cheap = false;   // running as the cheap preset (asked for, or after the watchdog)
    int passes = 0;       // shader passes: 0 .. 3 (first, mask, glow)
    // Barrel amount (0..1) the picture is drawn with; callers that map the mouse (render::Presentation::curvature)
    // copy it into their Presentation, and only a Presentation with curvature > 0 gets the warp.
    float curvature = 0.0F;
    std::string reason{};  // why it is not active / was reduced; empty when fine
};
// NOLINTEND(readability-redundant-member-init)

// Hidden-window mode (#453): automated runs (tests, headless, scripts, screenshots, benchmarks) never show a window on
// the developer's desktop. On for headless Platforms, set by the apps for their automated modes, and when the
// environment variable OA4_HIDE_WINDOWS is set (not empty, not 0; CTest sets it). Every Window created while it is on
// is created SDL_WINDOW_HIDDEN, and no code calls SDL_ShowWindow or raises/focuses a window.
void set_windows_hidden(bool hidden) noexcept;
[[nodiscard]] bool windows_hidden() noexcept;

class Window {
public:
    // Requires a live Platform. Throws PlatformError.
    explicit Window(const WindowOptions& options);
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;
    Window(Window&&) = delete;
    Window& operator=(Window&&) = delete;
    ~Window();

    // Next event, or nullopt when the queue is empty. Every event is also passed to ImGui first.
    [[nodiscard]] std::optional<Event> poll_event();

    // Drawable size in pixels (use for render::compute_presentation).
    [[nodiscard]] render::Size pixel_size() const;
    // Size in window coordinates (points).
    [[nodiscard]] render::Size size() const;
    // Pixels per point (1 on most Windows setups, 2 on Retina/HiDPI Wayland).
    [[nodiscard]] float pixel_density() const;
    // Content scale of the window's display (Windows "125 %" = 1.25); used to size ImGui.
    [[nodiscard]] float display_scale() const;
    // Pixel height of the window's display (desktop mode height x pixel density); 0 when SDL cannot tell.
    [[nodiscard]] int display_height_px() const;
    // Scale of the ImGui panels (initially display_scale()): rebuilds the style from the unscaled base style
    // (ScaleAllSizes on a fresh copy) and sets the font size so the text is re-rasterised sharp. Needs imgui.
    void set_ui_scale(float scale);
    [[nodiscard]] float ui_scale() const;

    // Relative mouse mode: cursor hidden and confined, motion events carry raw deltas without OS acceleration
    // (ADR 0007). Returns false (logged) if the platform refuses.
    bool set_relative_mouse(bool enabled);
    // Keeps the pointer inside the window (SDL mouse grab; "keep the mouse in the window" option, #178). Returns false
    // (logged) if the platform refuses.
    bool set_mouse_grab(bool enabled);
    [[nodiscard]] bool relative_mouse() const;
    // Shows or hides the system mouse pointer (games that draw their own cursor hide it over the canvas). Hidden stays
    // hidden: the ImGui backend shows the pointer again on every begin_ui_frame(), which is undone there. Visible
    // leaves the shape to ImGui (resize arrows, text caret).
    void set_system_cursor_visible(bool visible);
    // Returns false (logged as a warning) if vsync is unsupported, e.g. by the software renderer.
    bool set_vsync(bool enabled);
    void set_fullscreen(bool enabled);
    [[nodiscard]] bool fullscreen() const;
    // The SDL window is hidden (WindowOptions::hidden or windows_hidden()).
    [[nodiscard]] bool hidden() const;
    // Graphics settings (issue #180). The fullscreen display modes of the window's display in pixels, each size once,
    // largest first; empty when SDL cannot tell (e.g. the dummy driver).
    [[nodiscard]] std::vector<render::Size> fullscreen_modes() const;
    // The usable area of the window's display (without task bars) in pixels; {} when unknown.
    [[nodiscard]] render::Size usable_display_size() const;
    // The display mode fullscreen uses: the mode of the window's display closest to `pixels`, or {} = the desktop's
    // own (borderless fullscreen). False (logged) when the display has no such mode: fullscreen stays borderless.
    bool set_fullscreen_mode(render::Size pixels);
    // Window mode: resizes the window to about `pixels` drawable pixels (points = pixels / density), centred on its
    // display.
    void set_pixel_size(render::Size pixels);
    void set_title(std::string_view title);
    // Enables TextInputEvent (and the on-screen keyboard/IME where present).
    void set_text_input(bool enabled);

    [[nodiscard]] const RendererInfo& renderer_info() const noexcept;
    // The SDL_Window behind this window, untyped (the headers expose no SDL types): for other platform code only,
    // e.g. the parent of a file dialog (dialogs.hpp).
    [[nodiscard]] void* native_handle() const noexcept;

    // Starts the ImGui frame; call once per frame before any ImGui:: call (only with WindowOptions::imgui).
    void begin_ui_frame();
    // ImGui wants the mouse / keyboard (a panel is hovered or a text field is active): do not act on them.
    [[nodiscard]] bool ui_wants_mouse() const;
    [[nodiscard]] bool ui_wants_keyboard() const;

    // Uploads the canvas, draws it at `where` (nearest neighbour unless where.smooth), the ImGui frame on top and
    // presents. The texture is recreated when the canvas size changes. With `changed` (not null) only those
    // rectangles of the canvas changed since the last present() of the same image: only they are uploaded (the HD
    // window picture, D6 (b)); a new texture or another image is always uploaded whole.
    void present(const render::Rgba32Image& canvas, const render::Presentation& where,
                 const std::vector<render::Rect>* changed = nullptr);
    // GPU palette lookup (#25): uploads the 8-bit frame (a quarter of the RGBA bytes) and its palettes and converts it
    // in a shader, byte-equal to render::to_rgba32(pixels, base, regions). Without GPU support (gpu_palette_ready()
    // false, or a failing GPU pass) it converts on the CPU and calls present(), so it always draws. Callers use it only
    // for a plain frame (no HD layers, no CPU post step such as dialog zoom or focus view) and check
    // gpu_palette_ready() first to skip their own conversion.
    void present_indexed(const IndexedFrame& frame, const render::Presentation& where);
    [[nodiscard]] bool gpu_palette_ready() const noexcept;
    // HD map recolouring and layer composition on the GPU (#454): presents the window picture of `frame` (its size is
    // canvas * scale; `where` is as for present() with the picture as canvas). Draws the CPU picture of
    // frame.fallback() when a GPU call fails; callers use it only when gpu_palette_ready() and the frame needs no CPU
    // post step (focus view, dialog zoom).
    void present_hd(const HdGpuFrame& frame, const render::Presentation& where);
    // present_hd runs on the GPU (shader and textures ready, no failure so far).
    [[nodiscard]] bool gpu_hd_ready() const noexcept;
    // present_hd can also recolour the picture layer from planes (HdGpuFrame::picture_planes, #463).
    [[nodiscard]] bool gpu_hd_pictures_ready() const noexcept;
    // A window-sized opaque picture shown in the bars around the canvas instead of black (the title edge fill,
    // render/edge_fill.hpp); null = black bars. It must stay alive until the next set_backdrop; it is uploaded again
    // only when `generation` changes. A picture of another size than the window is ignored (black).
    void set_backdrop(const render::Rgba32Image* image, std::uint64_t generation);
    // The game pointer drawn by the window over the canvas and the bars (render/pointer_overlay.hpp), at window pixel
    // `top_left`; null = none. It must stay alive until the next call; uploaded again only when `generation` changes.
    void set_pointer_overlay(const render::Rgba32Image* sprite, std::uint64_t generation, render::Point top_left);
    // Display effect chain (#406): takes effect from the next present(). A no-op with a logged reason when the renderer
    // cannot do it (no GPU driver, no shader for its format, headless); effect off = today's single draw call, byte for
    // byte. The watchdog (render::EffectWatchdog) reduces or switches the effect off when frames get too slow.
    void set_display_effect(const render::DisplayEffect& effect);
    [[nodiscard]] const EffectStatus& effect_status() const noexcept;
    // Screenshots: the next present() reads the finished frame (canvas and ImGui, in pixels) back just before it
    // presents and passes it to `sink` once. Works with the dummy video driver (--headless).
    void grab_next_frame(std::function<void(const render::Rgba32Image&)> sink);

    // Benchmark (#440): milliseconds of the last present(): `upload_ms` = canvas to texture (CPU copy), `draw_ms` = the
    // rest (scaling, effect passes, ImGui) up to the end of the frame. Without set_bench_sync a GPU renderer only
    // queues the work, so draw_ms is then the CPU cost of recording it.
    struct PresentTimes {
        double upload_ms = 0;
        double draw_ms = 0;
    };
    [[nodiscard]] PresentTimes last_present_times() const noexcept;
    // Waits for the GPU to finish every present() (reads one pixel back before presenting), so draw_ms is the real
    // frame cost. Only for --bench-frames; it costs one pipeline stall per frame.
    void set_bench_sync(bool enabled);

private:
    void present_impl(const render::Rgba32Image* canvas, const IndexedFrame* indexed, const HdGpuFrame* hd,
                      const render::Presentation& where, const std::vector<render::Rect>* changed);
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace oa4::platform
