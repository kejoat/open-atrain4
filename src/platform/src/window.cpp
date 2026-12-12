#include "oa4/platform/window.hpp"

#include <SDL3/SDL.h>
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlrenderer3.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <format>
#include <iterator>
#include <string_view>

#include "display_shader_blobs.hpp"
#include "oa4/core/log.hpp"
#include "oa4/render/edge_fill.hpp"
#include "oa4/render/focus_view.hpp"
#include "oa4/render/framebuffer.hpp"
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

// automatic = the GPU driver first (silent fallback): its effect-off picture is byte-identical to the CPU picture
// (tests/platform/gpu_byte_exact_test.cpp; owner decision 2026-12-11, #406, #438). Automated runs (hidden windows,
// headless, offscreen/dummy video) keep SDL's default order unless the GPU driver is asked for.
constexpr bool kAutoPrefersGpu = true;

// One uniform block for both effect passes (the HLSL cbuffer): 3 x float4.
struct EffectUniforms {
    float g0[4];  // source grid w, h, destination w, h
    float g1[4];  // scanline strength, mask strength, barrel k, vignette
    float g2[4];  // scanline gain, mask gain, scanline profile, soft edge
    friend bool operator==(const EffectUniforms&, const EffectUniforms&) = default;
};

// The glow shader reads the same 3 x float4 block with its own meaning.
struct GlowUniforms {
    float g0[4];  // source grid w, h, destination w, h (pixels)
    float g1[4];  // taps per axis, cell size in window pixels, gain, unused
    float g2[4];
    friend bool operator==(const GlowUniforms&, const GlowUniforms&) = default;
};
constexpr float kGlowGain =
    1.0F;  // the bright parts are averaged, so the strength setting alone decides how much is added
constexpr float kGlowMaxAdd = 0.5F;  // strength 1 adds at most half the blurred picture: more washes the colours out
// Uniform block of the palette pass (HLSL cbuffer, display_palette.frag.hlsl): the region rectangles. The palettes are
// rows of a 256 x (kMaxRegions + 1) RGBA texture: row 0 is the base palette, rows 1..kMaxRegions the region palettes.
constexpr std::size_t kMaxRegions = 64;
constexpr std::size_t kPicRows = 2 + 32;  // picture layer palette table: base, window, up to 32 references
struct PaletteUniforms {
    float g0[4];  // canvas w, h, region count, unused
    std::int32_t rects[kMaxRegions][4];
    friend bool operator==(const PaletteUniforms&, const PaletteUniforms&) = default;
};
static_assert(sizeof(PaletteUniforms) == 16 + 16 * kMaxRegions, "no padding");

// Uniform block of the HD recolouring pass (display_hd.frag.hlsl): the palette shown now, then the reference palette.
struct HdUniforms {
    float g0[4];  // HD canvas w, h, unused, unused
    std::uint32_t pal[2][formats::Palette::kColors];
    friend bool operator==(const HdUniforms&, const HdUniforms&) = default;
};
static_assert(sizeof(HdUniforms) == 16 + 4 * 2 * 256, "no padding");

// One row of the palette texture: bytes r, g, b, 255.
void pack_palette_row(const formats::Palette& palette, std::uint32_t* out) noexcept {
    for (std::size_t i = 0; i < formats::Palette::kColors; ++i) {
        const formats::Rgb c = palette.colors[i];
        out[i] = static_cast<std::uint32_t>(c.r) | (static_cast<std::uint32_t>(c.g) << 8) |
                 (static_cast<std::uint32_t>(c.b) << 16) | 0xFF000000U;
    }
}

void pack_palette(const formats::Palette& palette, std::uint32_t* out) noexcept {
    for (std::size_t i = 0; i < formats::Palette::kColors; ++i) {
        const formats::Rgb c = palette.colors[i];
        out[i] = static_cast<std::uint32_t>(c.r) | (static_cast<std::uint32_t>(c.g) << 8) |
                 (static_cast<std::uint32_t>(c.b) << 16);
    }
}

// Keeps the average brightness roughly where it was: half of the exact compensation (the other half would clip whites).
float half_gain(float average_scale) {
    return 1.0F + 0.5F * (1.0F / std::max(average_scale, 0.25F) - 1.0F);
}

SDL_Renderer* create_renderer(SDL_Window* window, RendererChoice choice, bool want_effects, bool hidden,
                              std::string& note, bool& silent_note) {
    const char* hint = SDL_GetHint(SDL_HINT_RENDER_DRIVER);
    const std::string_view video = text_or(SDL_GetCurrentVideoDriver(), "");
    // SDL_RENDER_DRIVER (debugging) and the dummy driver (headless) keep today's choice.
    const bool fixed_by_env = (hint != nullptr && *hint != '\0') || video == "dummy";
    const bool automated = hidden || video == "offscreen";
    const char* name = nullptr;
    if (!fixed_by_env) {
        switch (choice) {
            case RendererChoice::software:
                name = "software";
                break;
            case RendererChoice::gpu:
                name = "gpu";
                break;
            case RendererChoice::automatic:
                name = ((kAutoPrefersGpu && !automated) || want_effects) ? "gpu" : nullptr;
                break;
            case RendererChoice::compatible:
                break;
        }
    }
    if (name != nullptr) {
        if (SDL_Renderer* r = SDL_CreateRenderer(window, name)) {
            return r;
        }
        note = std::format("renderer '{}' unavailable ({}); using SDL's default", name, text_or(SDL_GetError(), "?"));
        silent_note = choice == RendererChoice::automatic && !want_effects;  // the player never asked for the GPU
    }
    return SDL_CreateRenderer(window, nullptr);
}

}  // namespace

// A texture of palettes, one per row (256 RGBA8 colours each), and a copy of what it holds so that only changed rows
// are uploaded (#463).
struct PaletteTable {
    SDL_Texture* texture = nullptr;
    std::vector<std::uint32_t> held;  // rows x 256
    std::size_t valid = 0;            // rows of `held` the texture holds

    void destroy() noexcept {
        if (texture != nullptr) {
            SDL_DestroyTexture(texture);
            texture = nullptr;
        }
        valid = 0;
    }

    // Uploads the rows of `rows` (count x 256 colours) that differ from the texture, one SDL_UpdateTexture over the
    // changed span. False = SDL refused.
    bool upload(const std::vector<std::uint32_t>& rows, std::size_t count, bool* changed = nullptr) {
        constexpr std::size_t kW = formats::Palette::kColors;
        std::size_t first = count;
        std::size_t last = 0;
        for (std::size_t r = 0; r < count; ++r) {
            const auto at = static_cast<std::ptrdiff_t>(r * kW);
            const bool same =
                r < valid &&
                std::equal(rows.begin() + at, rows.begin() + at + static_cast<std::ptrdiff_t>(kW), held.begin() + at);
            if (!same) {
                first = std::min(first, r);
                last = r + 1;
            }
        }
        if (changed != nullptr) {
            *changed = first < last;
        }
        if (first >= last) {
            return true;
        }
        const SDL_Rect sr{0, static_cast<int>(first), static_cast<int>(kW), static_cast<int>(last - first)};
        if (!SDL_UpdateTexture(texture, &sr, rows.data() + first * kW, static_cast<int>(kW * 4))) {
            return false;
        }
        if (held.size() < count * kW) {
            held.resize(count * kW);
        }
        std::copy(rows.begin() + static_cast<std::ptrdiff_t>(first * kW),
                  rows.begin() + static_cast<std::ptrdiff_t>(last * kW),
                  held.begin() + static_cast<std::ptrdiff_t>(first * kW));
        valid = std::max(valid, last);
        return true;
    }
};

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
    bool bench_sync = false;       // set_bench_sync
    Window::PresentTimes times{};  // last present() (benchmark)
    bool imgui_frame = false;      // begin_ui_frame() called, ImGui::Render() pending
    bool cursor_hidden = false;    // set_system_cursor_visible(false): re-applied after the ImGui backend touched it
    RendererInfo info;

    // Display effect chain (#406). Only a "gpu" renderer with created shaders can run it.
    struct Chain {
        SDL_GPUDevice* device = nullptr;
        SDL_GPUShader* scan_shader = nullptr;
        SDL_GPUShader* mask_shader = nullptr;
        SDL_GPURenderState* scan_state = nullptr;
        SDL_GPURenderState* mask_state = nullptr;
        SDL_GPUShader* glow_shader = nullptr;
        SDL_GPURenderState* glow_state = nullptr;
        SDL_Texture* mid = nullptr;  // pass 1's result in window pixels, input of the mask and glow passes
        render::Size mid_size{};
        SDL_Texture* small = nullptr;  // glow target (window size / divisor), added over the picture
        render::Size small_size{};
    } chain;
    // GPU palette lookup (#25): the 8-bit canvas as an INDEX8 texture, a shader that applies the palettes into
    // `target`.
    struct PalettePass {
        SDL_GPUShader* shader = nullptr;
        SDL_GPURenderState* state = nullptr;
        SDL_Texture* index = nullptr;   // the canvas indices, streaming
        SDL_Palette* dummy = nullptr;   // INDEX8 textures need one to be drawn; our shader reads the raw indices
        SDL_Texture* target = nullptr;  // RGBA result, input of the plain draw or the effect chain
        PaletteTable palettes;          // 256 x (kMaxRegions + 1) RGBA: one palette per row, bound as 2nd sampler
        SDL_GPUSampler* sampler = nullptr;
        render::Size size{};  // index texture
        render::Size out{};   // target (the whole frame, or the enlarged crop)
        bool smooth = false;
        PaletteUniforms uniforms{};
        bool uniforms_valid = false;
        bool logged = false;  // the first GPU frame was logged
        bool broken = false;  // a GPU call failed: the CPU conversion takes over for the session
    } pal;
    // HD map recolouring and layer composition (#454): the HD canvas planes as textures, a shader that recolours them
    // into `map_target`, and the window picture `composite` the layers are drawn into.
    struct HdPass {
        SDL_GPUShader* shader = nullptr;
        SDL_GPUSampler* sampler = nullptr;
        SDL_GPURenderState* state = nullptr;  // binds `colours` as the second sampler: rebuilt with that texture
        SDL_Texture* index = nullptr;         // HD canvas indices (INDEX8, streaming)
        SDL_Texture* colours = nullptr;       // HD canvas true colours (RGBA32: b, g, r, flag)
        SDL_Texture* map_target = nullptr;    // the recoloured map, HD canvas size
        SDL_Palette* dummy = nullptr;
        render::Size size{};         // index, colours, map_target
        std::uint64_t uploaded = 0;  // map version the planes hold
        bool uploaded_valid = false;
        bool colours_blank = true;  // the colour texture is all zero
        std::vector<std::uint32_t> zeros;
        SDL_Texture* composite = nullptr;  // the window picture (render target)
        render::Size composite_size{};
        bool smooth = false;
        SDL_Texture* layer_pictures = nullptr;  // the picture layer
        render::Size pictures_size{};
        const render::Rgba32Image* pictures_image = nullptr;
        std::uint64_t pictures_version = 0;
        SDL_Texture* layer_canvas = nullptr;  // the canvas over the layers, uploaded where it changed (#463)
        render::Size canvas_size{};
        std::vector<std::uint8_t> canvas_copy;  // what layer_canvas holds, to find the changed tiles
        std::size_t canvas_updates = 0;         // SDL_UpdateTexture calls of the canvas layer (tests, bench)
        std::size_t canvas_bytes = 0;           // bytes uploaded for it, last frame
        // The picture layer as planes (#463)
        SDL_GPUShader* pic_shader = nullptr;
        SDL_GPURenderState* pic_state = nullptr;  // binds the colour plane and the palette table
        SDL_Texture* pic_index = nullptr;
        SDL_Texture* pic_colours = nullptr;
        SDL_Texture* pic_target = nullptr;  // the recoloured layer (alpha 0 where it has nothing)
        PaletteTable pic_palettes;          // 256 x kPicRows: base, window, references
        render::Size pic_size{};
        std::uint64_t pic_uploaded = 0;
        bool pic_uploaded_valid = false;
        bool pic_logged = false;
        bool pic_current = false;  // pic_target shows the planes with the palettes of the table
        std::vector<std::uint32_t> pic_rows;
        HdUniforms uniforms{};
        bool uniforms_valid = false;
        bool map_current = false;  // map_target holds the recolouring of the uploaded planes with `uniforms`
        bool logged = false;
        bool broken = false;  // a GPU call failed: the CPU window picture takes over for the session
    } hd;
    bool want_gpu_palette = true;
    std::string palette_error;            // why the palette pass is not available (empty = it is, or not tried)
    std::vector<std::uint32_t> pal_rows;  // the palette rows of the frame being drawn (run_palette)
    render::Rgba32Image cpu_rgba;         // present_indexed's CPU fallback
    render::Rgba32Image cpu_full;         // ... of a cropped frame: the whole canvas before the crop
    std::string chain_error;              // why the chain cannot run (empty = it can, or not tried)
    render::DisplayEffect requested{};
    bool have_request = false;
    bool degraded = false;      // the watchdog dropped to the cheap preset
    bool switched_off = false;  // the watchdog (or a failing pass) switched the effect off
    render::EffectWatchdog watchdog{};
    std::chrono::steady_clock::time_point last_present{};
    bool have_last_present = false;
    EffectUniforms uniforms{};
    bool uniforms_valid = false;
    GlowUniforms glow_uniforms{};
    bool glow_uniforms_valid = false;
    mutable bool logged_density = false;  // the "scanlines dropped, window too small" note is logged once
    EffectStatus status;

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
        destroy_palette();
        destroy_chain();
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

    void destroy_hd() noexcept {
        for (SDL_Texture** t : {&hd.index, &hd.colours, &hd.map_target, &hd.composite, &hd.layer_pictures,
                                &hd.layer_canvas, &hd.pic_index, &hd.pic_colours, &hd.pic_target}) {
            if (*t != nullptr) {
                SDL_DestroyTexture(*t);
                *t = nullptr;
            }
        }
        hd.pic_palettes.destroy();
        if (hd.state != nullptr) {
            SDL_DestroyGPURenderState(hd.state);
            hd.state = nullptr;
        }
        if (hd.pic_state != nullptr) {
            SDL_DestroyGPURenderState(hd.pic_state);
            hd.pic_state = nullptr;
        }
        if (hd.dummy != nullptr) {
            SDL_DestroyPalette(hd.dummy);
            hd.dummy = nullptr;
        }
        if (chain.device != nullptr) {
            if (hd.pic_shader != nullptr) {
                SDL_ReleaseGPUShader(chain.device, hd.pic_shader);
            }
            if (hd.sampler != nullptr) {
                SDL_ReleaseGPUSampler(chain.device, hd.sampler);
            }
            if (hd.shader != nullptr) {
                SDL_ReleaseGPUShader(chain.device, hd.shader);
            }
        }
        hd.sampler = nullptr;
        hd.shader = nullptr;
        hd.pic_shader = nullptr;
        hd.pic_size = {};
        hd.pic_uploaded_valid = false;
        hd.pic_current = false;
        hd.canvas_copy.clear();
        hd.size = {};
        hd.composite_size = {};
        hd.pictures_size = {};
        hd.canvas_size = {};
        hd.pictures_image = nullptr;
        hd.uploaded_valid = false;
        hd.uniforms_valid = false;
    }

    void destroy_palette() noexcept {
        destroy_hd();
        if (pal.index != nullptr) {
            SDL_DestroyTexture(pal.index);
            pal.index = nullptr;
        }
        if (pal.target != nullptr) {
            SDL_DestroyTexture(pal.target);
            pal.target = nullptr;
        }
        if (pal.state != nullptr) {
            SDL_DestroyGPURenderState(pal.state);
            pal.state = nullptr;
        }
        pal.palettes.destroy();
        if (pal.sampler != nullptr && chain.device != nullptr) {
            SDL_ReleaseGPUSampler(chain.device, pal.sampler);
        }
        pal.sampler = nullptr;
        if (pal.dummy != nullptr) {
            SDL_DestroyPalette(pal.dummy);
            pal.dummy = nullptr;
        }
        if (pal.shader != nullptr && chain.device != nullptr) {
            SDL_ReleaseGPUShader(chain.device, pal.shader);
        }
        pal.shader = nullptr;
        pal.size = {};
        pal.uniforms_valid = false;
        info.gpu_palette = false;
    }

    // Creates the palette shader; any failure leaves the CPU conversion in place.
    void init_palette() {
        if (!want_gpu_palette) {
            palette_error = "switched off (--gpu-palette off)";
            return;
        }
        const Blob blobs[] = {
            {SDL_GPU_SHADERFORMAT_DXIL, "main", shaders::kPaletteDxil, sizeof shaders::kPaletteDxil},
            {SDL_GPU_SHADERFORMAT_SPIRV, "main", shaders::kPaletteSpirv, sizeof shaders::kPaletteSpirv},
            {SDL_GPU_SHADERFORMAT_MSL, "main0", shaders::kPaletteMsl, sizeof shaders::kPaletteMsl},
        };
        const SDL_GPUShaderFormat formats = SDL_GetGPUShaderFormats(chain.device);
        for (const Blob& b : blobs) {
            if ((formats & b.format) != 0) {
                pal.shader = make_shader(b, "palette", 2);
                break;
            }
        }
        if (pal.shader != nullptr) {
            pal.palettes.texture = make_texture(
                renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING,
                {static_cast<std::int32_t>(formats::Palette::kColors), static_cast<std::int32_t>(kMaxRegions + 1)},
                SDL_BLENDMODE_NONE);
            pal.sampler = make_nearest_sampler();
            auto* gpu = gpu_texture(pal.palettes.texture);
            if (gpu != nullptr && pal.sampler != nullptr) {
                const SDL_GPUTextureSamplerBinding binding{gpu, pal.sampler};
                SDL_GPURenderStateCreateInfo ci{};
                ci.fragment_shader = pal.shader;
                ci.num_sampler_bindings = 1;
                ci.sampler_bindings = &binding;
                pal.state = SDL_CreateGPURenderState(renderer, &ci);
                if (pal.state == nullptr) {
                    chain_error = std::format("render state 'palette' failed on {}: {}", info.gpu_driver,
                                              text_or(SDL_GetError(), "?"));
                }
            } else {
                chain_error =
                    std::format("palette texture failed on {}: {}", info.gpu_driver, text_or(SDL_GetError(), "?"));
            }
        }
        if (pal.state == nullptr) {
            palette_error = chain_error.empty() ? "no usable palette shader" : chain_error;
            chain_error.clear();
            destroy_palette();
            return;
        }
        info.gpu_palette = true;
        OA4_LOG_INFO("platform", "GPU palette lookup ready on GPU backend {}", info.gpu_driver);
        init_hd(formats);
    }

    static SDL_GPUTexture* gpu_texture(SDL_Texture* t) {
        return t == nullptr ? nullptr
                            : static_cast<SDL_GPUTexture*>(SDL_GetPointerProperty(
                                  SDL_GetTextureProperties(t), SDL_PROP_TEXTURE_GPU_TEXTURE_POINTER, nullptr));
    }

    SDL_GPUSampler* make_nearest_sampler() {
        SDL_GPUSamplerCreateInfo si{};
        si.min_filter = SDL_GPU_FILTER_NEAREST;
        si.mag_filter = SDL_GPU_FILTER_NEAREST;
        si.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
        si.address_mode_u = si.address_mode_v = si.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        return SDL_CreateGPUSampler(chain.device, &si);
    }

    // The HD recolouring shader and its sampler; failing costs only the HD GPU path (the CPU window picture stays).
    void init_hd(SDL_GPUShaderFormat formats) {
        const Blob blobs[] = {
            {SDL_GPU_SHADERFORMAT_DXIL, "main", shaders::kHdDxil, sizeof shaders::kHdDxil},
            {SDL_GPU_SHADERFORMAT_SPIRV, "main", shaders::kHdSpirv, sizeof shaders::kHdSpirv},
            {SDL_GPU_SHADERFORMAT_MSL, "main0", shaders::kHdMsl, sizeof shaders::kHdMsl},
        };
        for (const Blob& b : blobs) {
            if ((formats & b.format) != 0) {
                hd.shader = make_shader(b, "hd", 2);
                break;
            }
        }
        hd.sampler = hd.shader != nullptr ? make_nearest_sampler() : nullptr;
        if (hd.shader == nullptr || hd.sampler == nullptr) {
            OA4_LOG_WARN("platform", "GPU HD recolouring not available: {}",
                         hd.shader == nullptr ? chain_error : std::string(text_or(SDL_GetError(), "?")));
            chain_error.clear();
            hd.broken = true;
            return;
        }
        const Blob pic_blobs[] = {
            {SDL_GPU_SHADERFORMAT_DXIL, "main", shaders::kPicturesDxil, sizeof shaders::kPicturesDxil},
            {SDL_GPU_SHADERFORMAT_SPIRV, "main", shaders::kPicturesSpirv, sizeof shaders::kPicturesSpirv},
            {SDL_GPU_SHADERFORMAT_MSL, "main0", shaders::kPicturesMsl, sizeof shaders::kPicturesMsl},
        };
        for (const Blob& b : pic_blobs) {
            if ((formats & b.format) != 0) {
                hd.pic_shader = make_shader(b, "pictures", 3);
                break;
            }
        }
        if (hd.pic_shader == nullptr) {
            OA4_LOG_WARN("platform", "GPU HD picture layer not available: {}", chain_error);
            chain_error.clear();
        }
        OA4_LOG_INFO("platform", "GPU HD recolouring ready{}", hd.pic_shader != nullptr ? " (with picture layer)" : "");
    }

    void fail_hd(const char* where) {
        detail::warn_sdl_error("GPU HD",
                               std::format("{} on {}: CPU window picture from now on", where, info.gpu_driver));
        hd.broken = true;
        SDL_SetGPURenderState(renderer, nullptr);
        SDL_SetRenderTarget(renderer, nullptr);
        SDL_SetRenderClipRect(renderer, nullptr);
    }

    static SDL_Texture* make_texture(SDL_Renderer* r, SDL_PixelFormat format, SDL_TextureAccess access,
                                     render::Size size, SDL_BlendMode blend) {
        SDL_Texture* t = SDL_CreateTexture(r, format, access, size.w, size.h);
        if (t != nullptr &&
            (!SDL_SetTextureBlendMode(t, blend) || !SDL_SetTextureScaleMode(t, SDL_SCALEMODE_NEAREST))) {
            SDL_DestroyTexture(t);
            return nullptr;
        }
        return t;
    }

    // The planes, the recoloured map and the render state that binds the colour plane (rebuilt with it).
    bool ensure_hd_planes(render::Size size) {
        if (hd.index != nullptr && hd.size == size) {
            return true;
        }
        for (SDL_Texture** t : {&hd.index, &hd.colours, &hd.map_target}) {
            if (*t != nullptr) {
                SDL_DestroyTexture(*t);
                *t = nullptr;
            }
        }
        if (hd.state != nullptr) {
            SDL_DestroyGPURenderState(hd.state);
            hd.state = nullptr;
        }
        hd.index =
            make_texture(renderer, SDL_PIXELFORMAT_INDEX8, SDL_TEXTUREACCESS_STREAMING, size, SDL_BLENDMODE_NONE);
        hd.colours =
            make_texture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, size, SDL_BLENDMODE_NONE);
        hd.map_target =
            make_texture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, size, SDL_BLENDMODE_NONE);
        if (hd.index == nullptr || hd.colours == nullptr || hd.map_target == nullptr) {
            fail_hd("textures");
            return false;
        }
        if (hd.dummy == nullptr) {
            hd.dummy = SDL_CreatePalette(256);
        }
        auto* colour_gpu = static_cast<SDL_GPUTexture*>(SDL_GetPointerProperty(
            SDL_GetTextureProperties(hd.colours), SDL_PROP_TEXTURE_GPU_TEXTURE_POINTER, nullptr));
        if (hd.dummy == nullptr || !SDL_SetTexturePalette(hd.index, hd.dummy) || colour_gpu == nullptr) {
            fail_hd("texture palette or colour plane");
            return false;
        }
        const SDL_GPUTextureSamplerBinding binding{colour_gpu, hd.sampler};
        SDL_GPURenderStateCreateInfo ci{};
        ci.fragment_shader = hd.shader;
        ci.num_sampler_bindings = 1;
        ci.sampler_bindings = &binding;
        hd.state = SDL_CreateGPURenderState(renderer, &ci);
        if (hd.state == nullptr) {
            fail_hd("render state");
            return false;
        }
        hd.size = size;
        hd.uploaded_valid = false;
        hd.colours_blank = false;  // fresh texture: content undefined, upload it
        hd.uniforms_valid = false;
        hd.map_current = false;
        OA4_LOG_DEBUG("platform", "HD recolouring textures {}x{} created", size.w, size.h);
        return true;
    }

    bool upload_hd_planes(const HdGpuMap& m) {
        const render::HdCanvas& c = *m.canvas;
        const render::Size size = c.size();
        const bool partial = !m.full && hd.uploaded_valid && hd.uploaded == m.base_version;
        const std::span<const std::uint8_t> idx = c.indices();
        const std::span<const std::uint32_t> col = c.colours();
        const render::Rect whole{0, 0, size.w, size.h};
        const render::Rect one[] = {whole};
        const std::span<const render::Rect> rects = partial ? m.changed : std::span<const render::Rect>(one);
        if (!partial || !rects.empty()) {
            for (const render::Rect& r0 : rects) {
                const render::Rect r = render::intersect(r0, whole);
                if (r.empty()) {
                    continue;
                }
                const SDL_Rect sr{r.x, r.y, r.w, r.h};
                const std::size_t at =
                    static_cast<std::size_t>(r.y) * static_cast<std::size_t>(size.w) + static_cast<std::size_t>(r.x);
                if (!SDL_UpdateTexture(hd.index, &sr, idx.data() + at, size.w)) {
                    fail_hd("index upload");
                    return false;
                }
                if (!col.empty()) {
                    if (!SDL_UpdateTexture(hd.colours, &sr, col.data() + at, size.w * 4)) {
                        fail_hd("colour upload");
                        return false;
                    }
                }
            }
        }
        if (col.empty() && (!hd.colours_blank || !partial)) {
            // No true colours (yet): the plane must read as zero. A full upload clears it, a partial one cannot
            // have changed it.
            if (!hd.colours_blank || !partial) {
                hd.zeros.assign(static_cast<std::size_t>(size.w) * static_cast<std::size_t>(size.h), 0);
                if (!SDL_UpdateTexture(hd.colours, nullptr, hd.zeros.data(), size.w * 4)) {
                    fail_hd("colour clear");
                    return false;
                }
            }
            hd.colours_blank = true;
        } else if (!col.empty()) {
            hd.colours_blank = false;
        }
        hd.uploaded = m.version;
        hd.uploaded_valid = true;
        return true;
    }

    // The picture layer planes, their palette table and the render state that binds colour plane and table.
    bool ensure_pic_planes(render::Size size) {
        if (hd.pic_index != nullptr && hd.pic_size == size) {
            return true;
        }
        for (SDL_Texture** t : {&hd.pic_index, &hd.pic_colours, &hd.pic_target}) {
            if (*t != nullptr) {
                SDL_DestroyTexture(*t);
                *t = nullptr;
            }
        }
        hd.pic_palettes.destroy();
        if (hd.pic_state != nullptr) {
            SDL_DestroyGPURenderState(hd.pic_state);
            hd.pic_state = nullptr;
        }
        hd.pic_index =
            make_texture(renderer, SDL_PIXELFORMAT_INDEX8, SDL_TEXTUREACCESS_STREAMING, size, SDL_BLENDMODE_NONE);
        hd.pic_colours =
            make_texture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, size, SDL_BLENDMODE_NONE);
        hd.pic_target =
            make_texture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, size, SDL_BLENDMODE_BLEND);
        hd.pic_palettes.texture =
            make_texture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING,
                         {static_cast<std::int32_t>(formats::Palette::kColors), static_cast<std::int32_t>(kPicRows)},
                         SDL_BLENDMODE_NONE);
        if (hd.dummy == nullptr) {
            hd.dummy = SDL_CreatePalette(256);
        }
        SDL_GPUTexture* colour_gpu = gpu_texture(hd.pic_colours);
        SDL_GPUTexture* table_gpu = gpu_texture(hd.pic_palettes.texture);
        if (hd.pic_index == nullptr || hd.pic_colours == nullptr || hd.pic_target == nullptr || hd.dummy == nullptr ||
            !SDL_SetTexturePalette(hd.pic_index, hd.dummy) || colour_gpu == nullptr || table_gpu == nullptr) {
            fail_hd("picture layer textures");
            return false;
        }
        const SDL_GPUTextureSamplerBinding bindings[] = {{colour_gpu, hd.sampler}, {table_gpu, hd.sampler}};
        SDL_GPURenderStateCreateInfo ci{};
        ci.fragment_shader = hd.pic_shader;
        ci.num_sampler_bindings = 2;
        ci.sampler_bindings = bindings;
        hd.pic_state = SDL_CreateGPURenderState(renderer, &ci);
        if (hd.pic_state == nullptr) {
            fail_hd("picture layer render state");
            return false;
        }
        const float g0[4] = {static_cast<float>(size.w), static_cast<float>(size.h), 0.0F, 0.0F};
        if (!SDL_SetGPURenderStateFragmentUniforms(hd.pic_state, 0, g0, sizeof g0)) {
            fail_hd("picture layer uniforms");
            return false;
        }
        hd.pic_size = size;
        hd.pic_uploaded_valid = false;
        hd.pic_current = false;
        return true;
    }

    // Uploads the planes (what changed, or all), then the palette table; draws the layer into pic_target when anything
    // changed. False = a GPU call failed (hd.broken).
    bool run_pictures(const HdGpuPictures& p) {
        if (p.size.w <= 0 || p.size.h <= 0 || p.base == nullptr ||
            p.indices.size() != static_cast<std::size_t>(p.size.w) * static_cast<std::size_t>(p.size.h) ||
            p.colours.size() != p.indices.size() || p.references.size() > 32) {
            fail_hd("picture layer planes");
            return false;
        }
        if (!ensure_pic_planes(p.size)) {
            return false;
        }
        const bool partial = !p.full && hd.pic_uploaded_valid && hd.pic_uploaded == p.base_version;
        if (!partial || p.version != hd.pic_uploaded) {
            const render::Rect whole{0, 0, p.size.w, p.size.h};
            const render::Rect r = partial ? render::intersect(p.changed, whole) : whole;
            if (!r.empty()) {
                const SDL_Rect sr{r.x, r.y, r.w, r.h};
                const std::size_t at =
                    static_cast<std::size_t>(r.y) * static_cast<std::size_t>(p.size.w) + static_cast<std::size_t>(r.x);
                if (!SDL_UpdateTexture(hd.pic_index, &sr, p.indices.data() + at, p.size.w) ||
                    !SDL_UpdateTexture(hd.pic_colours, &sr, p.colours.data() + at, p.size.w * 4)) {
                    fail_hd("picture layer upload");
                    return false;
                }
            }
            hd.pic_uploaded = p.version;
            hd.pic_uploaded_valid = true;
            hd.pic_current = false;
        }
        // The palette table: base, window (the base again when there is none), references.
        const std::size_t rows = 2 + p.references.size();
        hd.pic_rows.resize(rows * formats::Palette::kColors);
        pack_palette_row(*p.base, hd.pic_rows.data());
        pack_palette_row(p.window != nullptr ? *p.window : *p.base, hd.pic_rows.data() + formats::Palette::kColors);
        for (std::size_t i = 0; i < p.references.size(); ++i) {
            const formats::Palette& ref = p.references[i] != nullptr ? *p.references[i] : *p.base;
            pack_palette_row(ref, hd.pic_rows.data() + (2 + i) * formats::Palette::kColors);
        }
        bool table_changed = false;
        if (!hd.pic_palettes.upload(hd.pic_rows, rows, &table_changed)) {
            fail_hd("picture layer palettes");
            return false;
        }
        if (table_changed) {
            hd.pic_current = false;
        }
        if (!hd.pic_current) {
            const bool ok = SDL_SetRenderTarget(renderer, hd.pic_target) &&
                            SDL_SetGPURenderState(renderer, hd.pic_state) &&
                            SDL_RenderTexture(renderer, hd.pic_index, nullptr, nullptr);
            SDL_SetGPURenderState(renderer, nullptr);
            if (!SDL_SetRenderTarget(renderer, nullptr) || !ok) {
                fail_hd("picture layer draw");
                return false;
            }
            hd.pic_current = true;
        }
        if (!hd.pic_logged) {
            hd.pic_logged = true;
            OA4_LOG_INFO("platform", "first frame with the HD picture layer through the GPU ({}x{})", p.size.w,
                         p.size.h);
        }
        return true;
    }

    // The canvas layer: only the 32 x 32 tiles whose pixels differ from what the texture holds are uploaded, runs of
    // neighbouring tiles in one call (a static map frame changes a few tiles; a scroll or a fade, most of them).
    bool upload_canvas_layer(const render::Rgba32Image& img) {
        constexpr std::int32_t kTile = 32;
        constexpr std::size_t kMaxRuns = 96;  // more calls than this: one whole upload is cheaper
        const std::size_t pitch = img.pitch();
        hd.canvas_bytes = 0;
        hd.canvas_updates = 0;
        const bool fresh =
            hd.layer_canvas == nullptr || hd.canvas_size != img.size || hd.canvas_copy.size() != img.bytes.size();
        if (!fresh) {
            const std::int32_t cols = (img.size.w + kTile - 1) / kTile;
            const std::int32_t rows = (img.size.h + kTile - 1) / kTile;
            std::vector<SDL_Rect> runs;
            for (std::int32_t ty = 0; ty < rows && runs.size() <= kMaxRuns; ++ty) {
                const std::int32_t y0 = ty * kTile;
                const std::int32_t h = std::min(kTile, img.size.h - y0);
                std::int32_t run = -1;
                for (std::int32_t tx = 0; tx <= cols; ++tx) {
                    bool dirty = false;
                    if (tx < cols) {
                        const std::int32_t x0 = tx * kTile;
                        const std::size_t len = static_cast<std::size_t>(std::min(kTile, img.size.w - x0)) * 4;
                        for (std::int32_t y = y0; y < y0 + h && !dirty; ++y) {
                            const std::size_t at =
                                static_cast<std::size_t>(y) * pitch + static_cast<std::size_t>(x0) * 4;
                            dirty = std::memcmp(img.bytes.data() + at, hd.canvas_copy.data() + at, len) != 0;
                        }
                    }
                    if (dirty && run < 0) {
                        run = tx;
                    } else if (!dirty && run >= 0) {
                        runs.push_back({run * kTile, y0, std::min(tx * kTile, img.size.w) - run * kTile, h});
                        run = -1;
                    }
                }
            }
            if (runs.size() <= kMaxRuns) {
                for (const SDL_Rect& r : runs) {
                    const std::size_t at = static_cast<std::size_t>(r.y) * pitch + static_cast<std::size_t>(r.x) * 4;
                    if (!SDL_UpdateTexture(hd.layer_canvas, &r, img.bytes.data() + at, static_cast<int>(pitch))) {
                        return false;
                    }
                    for (std::int32_t y = r.y; y < r.y + r.h; ++y) {
                        const std::size_t row = static_cast<std::size_t>(y) * pitch + static_cast<std::size_t>(r.x) * 4;
                        std::memcpy(hd.canvas_copy.data() + row, img.bytes.data() + row,
                                    static_cast<std::size_t>(r.w) * 4);
                    }
                    hd.canvas_bytes += static_cast<std::size_t>(r.w) * static_cast<std::size_t>(r.h) * 4;
                    ++hd.canvas_updates;
                }
                return true;
            }
        }
        if (hd.layer_canvas == nullptr || hd.canvas_size != img.size) {
            if (hd.layer_canvas != nullptr) {
                SDL_DestroyTexture(hd.layer_canvas);
            }
            hd.layer_canvas = make_texture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, img.size,
                                           SDL_BLENDMODE_BLEND);
            hd.canvas_size = img.size;
        }
        if (hd.layer_canvas == nullptr ||
            !SDL_UpdateTexture(hd.layer_canvas, nullptr, img.bytes.data(), static_cast<int>(pitch))) {
            hd.canvas_copy.clear();
            return false;
        }
        hd.canvas_copy = img.bytes;
        hd.canvas_bytes = img.bytes.size();
        hd.canvas_updates = 1;
        return true;
    }

    // The window picture of `f` into hd.composite. False = a GPU call failed (hd.broken, nothing shown yet).
    bool run_hd(const HdGpuFrame& f, bool smooth) {
        const HdGpuMap& m = f.map;
        const render::Size comp{f.canvas->size.w * f.scale, f.canvas->size.h * f.scale};
        if (!ensure_hd_planes(m.canvas->size())) {
            return false;
        }
        if (hd.composite == nullptr || hd.composite_size != comp) {
            if (hd.composite != nullptr) {
                SDL_DestroyTexture(hd.composite);
            }
            hd.composite =
                make_texture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, comp, SDL_BLENDMODE_NONE);
            if (hd.composite == nullptr) {
                fail_hd("composite texture");
                return false;
            }
            hd.composite_size = comp;
            hd.smooth = false;
        }
        if (hd.smooth != smooth) {
            SDL_SetTextureScaleMode(hd.composite, smooth ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
            hd.smooth = smooth;
        }
        if (m.version != hd.uploaded || !hd.uploaded_valid) {
            if (!upload_hd_planes(m)) {
                return false;
            }
            hd.map_current = false;
        }
        HdUniforms u{};
        u.g0[0] = static_cast<float>(m.canvas->size().w);
        u.g0[1] = static_cast<float>(m.canvas->size().h);
        pack_palette(*m.palette, u.pal[0]);
        pack_palette(*m.reference, u.pal[1]);
        if (!hd.uniforms_valid || !(u == hd.uniforms)) {
            if (!SDL_SetGPURenderStateFragmentUniforms(hd.state, 0, &u, sizeof u)) {
                fail_hd("uniforms");
                return false;
            }
            hd.uniforms = u;
            hd.uniforms_valid = true;
            hd.map_current = false;
        }
        // Layer images: the picture layer when its version changed, the canvas every frame.
        const auto upload_layer = [&](SDL_Texture*& tex, render::Size& have, const render::Rgba32Image& img,
                                      bool force) {
            if (tex == nullptr || have != img.size) {
                if (tex != nullptr) {
                    SDL_DestroyTexture(tex);
                }
                tex = make_texture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, img.size,
                                   SDL_BLENDMODE_BLEND);
                have = img.size;
                force = true;
            }
            return tex != nullptr &&
                   (!force || SDL_UpdateTexture(tex, nullptr, img.bytes.data(), static_cast<int>(img.pitch())));
        };
        const bool planes = f.picture_planes != nullptr;
        if (planes && (hd.pic_shader == nullptr || !run_pictures(*f.picture_planes))) {
            if (!hd.broken) {
                fail_hd("picture layer");
            }
            return false;
        }
        if (!planes && f.pictures != nullptr) {
            const bool same_image =
                hd.pictures_image == f.pictures && hd.layer_pictures != nullptr && hd.pictures_size == f.pictures->size;
            const bool partial = same_image && !f.pictures_full && hd.pictures_version == f.pictures_base_version;
            bool ok_up = true;
            if (partial && hd.pictures_version != f.pictures_version) {
                const render::Rect part =
                    render::intersect(f.pictures_changed, {0, 0, f.pictures->size.w, f.pictures->size.h});
                if (!part.empty()) {
                    const SDL_Rect sr{part.x, part.y, part.w, part.h};
                    ok_up = SDL_UpdateTexture(hd.layer_pictures, &sr,
                                              f.pictures->bytes.data() +
                                                  static_cast<std::size_t>(part.y) * f.pictures->pitch() +
                                                  static_cast<std::size_t>(part.x) * 4,
                                              static_cast<int>(f.pictures->pitch()));
                }
            } else if (!partial) {
                ok_up = upload_layer(hd.layer_pictures, hd.pictures_size, *f.pictures,
                                     hd.pictures_image != f.pictures || hd.pictures_version != f.pictures_version);
            }
            if (!ok_up) {
                fail_hd("picture layer");
                return false;
            }
            hd.pictures_image = f.pictures;
            hd.pictures_version = f.pictures_version;
        }
        if (!upload_canvas_layer(*f.canvas)) {
            fail_hd("canvas layer");
            return false;
        }
        // 1. the map layer recoloured into map_target
        bool ok = true;
        if (!hd.map_current) {  // only when the planes or the palettes changed
            ok = SDL_SetRenderTarget(renderer, hd.map_target) && SDL_SetGPURenderState(renderer, hd.state) &&
                 SDL_RenderTexture(renderer, hd.index, nullptr, nullptr);
            SDL_SetGPURenderState(renderer, nullptr);
            hd.map_current = ok;
        }
        // 2. black, the map in its view, the picture layer, the canvas
        const SDL_Rect clip{m.view.x * f.scale, m.view.y * f.scale, m.view.w * f.scale, m.view.h * f.scale};
        const SDL_FRect map_dst{static_cast<float>(clip.x), static_cast<float>(clip.y),
                                static_cast<float>(m.canvas->size().w * m.px),
                                static_cast<float>(m.canvas->size().h * m.px)};
        const render::Size pic_size = planes                  ? f.picture_planes->size
                                      : f.pictures != nullptr ? f.pictures->size
                                                              : render::Size{};
        const SDL_FRect pic_dst{0, 0, static_cast<float>(pic_size.w * f.picture_px),
                                static_cast<float>(pic_size.h * f.picture_px)};
        const SDL_FRect canvas_dst{0, 0, static_cast<float>(comp.w), static_cast<float>(comp.h)};
        ok = ok && SDL_SetRenderTarget(renderer, hd.composite) && SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255) &&
             SDL_RenderClear(renderer) && SDL_SetRenderClipRect(renderer, &clip) &&
             SDL_RenderTexture(renderer, hd.map_target, nullptr, &map_dst) && SDL_SetRenderClipRect(renderer, nullptr);
        if (ok && planes) {
            ok = SDL_RenderTexture(renderer, hd.pic_target, nullptr, &pic_dst);
        } else if (ok && f.pictures != nullptr) {
            ok = SDL_RenderTexture(renderer, hd.layer_pictures, nullptr, &pic_dst);
        }
        ok = ok && SDL_RenderTexture(renderer, hd.layer_canvas, nullptr, &canvas_dst);
        if (!SDL_SetRenderTarget(renderer, nullptr) || !ok) {
            fail_hd("draw");
            return false;
        }
        return true;
    }

    void fail_palette(const char* where) {
        detail::warn_sdl_error("GPU palette",
                               std::format("{} on {}: CPU conversion from now on", where, info.gpu_driver));
        palette_error = std::format("GPU pass failed ({})", where);
        pal.broken = true;
        info.gpu_palette = false;
        SDL_SetGPURenderState(renderer, nullptr);
        SDL_SetRenderTarget(renderer, nullptr);
    }

    bool ensure_palette_textures(render::Size size, render::Size out) {
        if (pal.index != nullptr && pal.size == size && pal.out == out) {
            return true;
        }
        if (pal.index != nullptr) {
            SDL_DestroyTexture(pal.index);
            pal.index = nullptr;
        }
        if (pal.target != nullptr) {
            SDL_DestroyTexture(pal.target);
            pal.target = nullptr;
        }
        pal.index = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_INDEX8, SDL_TEXTUREACCESS_STREAMING, size.w, size.h);
        pal.target = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, out.w, out.h);
        if (pal.index == nullptr || pal.target == nullptr) {
            fail_palette("textures");
            return false;
        }
        if (pal.dummy == nullptr) {
            pal.dummy = SDL_CreatePalette(256);
        }
        if (pal.dummy == nullptr || !SDL_SetTexturePalette(pal.index, pal.dummy)) {
            fail_palette("texture palette");
            return false;
        }
        if (!SDL_SetTextureBlendMode(pal.index, SDL_BLENDMODE_NONE) ||
            !SDL_SetTextureScaleMode(pal.index, SDL_SCALEMODE_NEAREST) ||
            !SDL_SetTextureBlendMode(pal.target, SDL_BLENDMODE_NONE)) {
            fail_palette("texture modes");
            return false;
        }
        pal.size = size;
        pal.out = out;
        pal.smooth = true;  // force the scale mode on the next frame
        pal.uniforms_valid = false;
        OA4_LOG_DEBUG("platform", "palette pass textures {}x{} created", size.w, size.h);
        return true;
    }

    // The size of the picture an IndexedFrame becomes: the canvas, or its enlarged crop.
    static render::Size indexed_out_size(const IndexedFrame& f) {
        return f.crop.empty() ? f.pixels->size()
                              : render::Size{f.crop.w * std::max(f.prescale, 1), f.crop.h * std::max(f.prescale, 1)};
    }

    // The CPU conversion of an IndexedFrame into cpu_rgba (also the crop and enlargement).
    void convert_indexed_cpu(const IndexedFrame& f) {
        if (f.crop.empty()) {
            render::to_rgba32(*f.pixels, *f.base, f.regions, cpu_rgba);
            return;
        }
        render::to_rgba32(*f.pixels, *f.base, f.regions, cpu_full);
        render::crop_scaled(cpu_full, 1, f.crop, f.prescale, cpu_rgba);
    }

    // Uploads the indices and runs the palette shader into pal.target. False = fall back to the CPU conversion.
    bool run_palette(const IndexedFrame& f, bool smooth) {
        const render::Size size = f.pixels->size();
        if (!ensure_palette_textures(size, indexed_out_size(f))) {
            return false;
        }
        if (pal.smooth != smooth) {
            if (!SDL_SetTextureScaleMode(pal.target, smooth ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST)) {
                detail::warn_sdl_error("SDL_SetTextureScaleMode", smooth ? "linear" : "nearest");
            }
            pal.smooth = smooth;
        }
        const std::span<const std::uint8_t> px = f.pixels->pixels();
        if (!SDL_UpdateTexture(pal.index, nullptr, px.data(), size.w)) {
            fail_palette("index upload");
            return false;
        }
        PaletteUniforms u{};
        u.g0[0] = static_cast<float>(size.w);
        u.g0[1] = static_cast<float>(size.h);
        u.g0[2] = static_cast<float>(f.regions.size());
        // The palette rows: base, then one per region (a skipped region keeps a copy of the base: never selected).
        const std::size_t rows = f.regions.size() + 1;
        pal_rows.resize(rows * formats::Palette::kColors);
        pack_palette_row(*f.base, pal_rows.data());
        for (std::size_t i = 0; i < f.regions.size(); ++i) {
            const render::PaletteRegion& r = f.regions[i];
            // Clipped like render::to_rgba32 (a null palette skips the region: an empty rectangle).
            const std::int64_t x0 = std::max<std::int64_t>(r.rect.x, 0);
            const std::int64_t y0 = std::max<std::int64_t>(r.rect.y, 0);
            const std::int64_t x1 = std::min<std::int64_t>(std::int64_t{r.rect.x} + r.rect.w, size.w);
            const std::int64_t y1 = std::min<std::int64_t>(std::int64_t{r.rect.y} + r.rect.h, size.h);
            if (r.palette != nullptr && x0 < x1 && y0 < y1) {
                u.rects[i][0] = static_cast<std::int32_t>(x0);
                u.rects[i][1] = static_cast<std::int32_t>(y0);
                u.rects[i][2] = static_cast<std::int32_t>(x1);
                u.rects[i][3] = static_cast<std::int32_t>(y1);
                pack_palette_row(*r.palette, pal_rows.data() + (i + 1) * formats::Palette::kColors);
            }  // else rect stays 0,0,0,0: matches no pixel
        }
        if (!pal.palettes.upload(pal_rows, rows)) {
            fail_palette("palette upload");
            return false;
        }
        if (!pal.uniforms_valid || !(u == pal.uniforms)) {
            if (!SDL_SetGPURenderStateFragmentUniforms(pal.state, 0, &u, sizeof u)) {
                fail_palette("uniforms");
                return false;
            }
            pal.uniforms = u;
            pal.uniforms_valid = true;
        }
        const SDL_FRect src{static_cast<float>(f.crop.x), static_cast<float>(f.crop.y), static_cast<float>(f.crop.w),
                            static_cast<float>(f.crop.h)};
        const bool ok = SDL_SetRenderTarget(renderer, pal.target) && SDL_SetGPURenderState(renderer, pal.state) &&
                        SDL_RenderTexture(renderer, pal.index, f.crop.empty() ? nullptr : &src, nullptr);
        SDL_SetGPURenderState(renderer, nullptr);
        if (!SDL_SetRenderTarget(renderer, nullptr) || !ok) {
            fail_palette("draw");
            return false;
        }
        return true;
    }

    void destroy_chain() noexcept {
        if (chain.mid != nullptr) {
            SDL_DestroyTexture(chain.mid);
            chain.mid = nullptr;
        }
        if (chain.small != nullptr) {
            SDL_DestroyTexture(chain.small);
            chain.small = nullptr;
        }
        if (chain.glow_state != nullptr) {
            SDL_DestroyGPURenderState(chain.glow_state);
            chain.glow_state = nullptr;
        }
        if (chain.scan_state != nullptr) {
            SDL_DestroyGPURenderState(chain.scan_state);
            chain.scan_state = nullptr;
        }
        if (chain.mask_state != nullptr) {
            SDL_DestroyGPURenderState(chain.mask_state);
            chain.mask_state = nullptr;
        }
        if (chain.device != nullptr) {
            if (chain.scan_shader != nullptr) {
                SDL_ReleaseGPUShader(chain.device, chain.scan_shader);
            }
            if (chain.mask_shader != nullptr) {
                SDL_ReleaseGPUShader(chain.device, chain.mask_shader);
            }
        }
        if (chain.device != nullptr && chain.glow_shader != nullptr) {
            SDL_ReleaseGPUShader(chain.device, chain.glow_shader);
        }
        chain.scan_shader = chain.mask_shader = chain.glow_shader = nullptr;
        uniforms_valid = glow_uniforms_valid = false;
        info.gpu_effects = false;
    }

    // One precompiled blob per SDL GPU shader format (scripts/gen-shaders.py); SPIRV-Cross renames main to main0 for
    // MSL.
    struct Blob {
        SDL_GPUShaderFormat format;
        const char* entry;
        const unsigned char* code;
        std::size_t size;
    };

    SDL_GPUShader* make_shader(const Blob& blob, const char* what, std::uint32_t samplers = 1) {
        SDL_GPUShaderCreateInfo ci{};
        ci.code = blob.code;
        ci.code_size = blob.size;
        ci.entrypoint = blob.entry;
        ci.format = blob.format;
        ci.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
        ci.num_samplers = samplers;
        ci.num_uniform_buffers = 1;
        SDL_GPUShader* shader = SDL_CreateGPUShader(chain.device, &ci);
        if (shader == nullptr) {
            chain_error =
                std::format("shader '{}' rejected by {}: {}", what, info.gpu_driver, text_or(SDL_GetError(), "?"));
        }
        return shader;
    }

    SDL_GPURenderState* make_state(SDL_GPUShader* shader, const char* what) {
        SDL_GPURenderStateCreateInfo ci{};
        ci.fragment_shader = shader;
        SDL_GPURenderState* state = SDL_CreateGPURenderState(renderer, &ci);
        if (state == nullptr) {
            chain_error =
                std::format("render state '{}' failed on {}: {}", what, info.gpu_driver, text_or(SDL_GetError(), "?"));
        }
        return state;
    }

    // Creates the shaders for the GPU renderer; any failure leaves the renderer as it is and only the effects off.
    void init_chain() {
        if (info.name != "gpu") {
            chain_error = std::format("renderer '{}' has no GPU render states (start with --renderer gpu)", info.name);
            return;
        }
        chain.device = SDL_GetGPURendererDevice(renderer);
        if (chain.device == nullptr) {
            chain_error = std::format("no GPU device behind the renderer: {}", text_or(SDL_GetError(), "?"));
            return;
        }
        info.gpu_driver = text_or(SDL_GetGPUDeviceDriver(chain.device), "?");
        const SDL_GPUShaderFormat formats = SDL_GetGPUShaderFormats(chain.device);
        // Preference order: the backend's own format first (Direct3D 12, Vulkan, Metal).
        const Blob scan[] = {
            {SDL_GPU_SHADERFORMAT_DXIL, "main", shaders::kScanDxil, sizeof shaders::kScanDxil},
            {SDL_GPU_SHADERFORMAT_SPIRV, "main", shaders::kScanSpirv, sizeof shaders::kScanSpirv},
            {SDL_GPU_SHADERFORMAT_MSL, "main0", shaders::kScanMsl, sizeof shaders::kScanMsl},
        };
        const Blob mask[] = {
            {SDL_GPU_SHADERFORMAT_DXIL, "main", shaders::kMaskDxil, sizeof shaders::kMaskDxil},
            {SDL_GPU_SHADERFORMAT_SPIRV, "main", shaders::kMaskSpirv, sizeof shaders::kMaskSpirv},
            {SDL_GPU_SHADERFORMAT_MSL, "main0", shaders::kMaskMsl, sizeof shaders::kMaskMsl},
        };
        const Blob glow[] = {
            {SDL_GPU_SHADERFORMAT_DXIL, "main", shaders::kGlowDxil, sizeof shaders::kGlowDxil},
            {SDL_GPU_SHADERFORMAT_SPIRV, "main", shaders::kGlowSpirv, sizeof shaders::kGlowSpirv},
            {SDL_GPU_SHADERFORMAT_MSL, "main0", shaders::kGlowMsl, sizeof shaders::kGlowMsl},
        };
        const Blob* scan_blob = nullptr;
        const Blob* mask_blob = nullptr;
        const Blob* glow_blob = nullptr;
        for (std::size_t i = 0; i < std::size(scan); ++i) {
            if ((formats & scan[i].format) != 0) {
                scan_blob = &scan[i];
                mask_blob = &mask[i];
                glow_blob = &glow[i];
                break;
            }
        }
        init_palette();
        if (scan_blob == nullptr) {
            chain_error =
                std::format("no effect shader for the '{}' GPU backend (formats 0x{:x}; built in: DXIL, SPIR-V, MSL)",
                            info.gpu_driver, static_cast<std::uint64_t>(formats));
            return;
        }
        chain.scan_shader = make_shader(*scan_blob, "scan");
        chain.mask_shader = chain.scan_shader != nullptr ? make_shader(*mask_blob, "mask") : nullptr;
        chain.glow_shader = chain.mask_shader != nullptr ? make_shader(*glow_blob, "glow") : nullptr;
        if (chain.glow_shader != nullptr) {
            chain.scan_state = make_state(chain.scan_shader, "scan");
        }
        if (chain.scan_state != nullptr) {
            chain.mask_state = make_state(chain.mask_shader, "mask");
        }
        if (chain.mask_state != nullptr) {
            chain.glow_state = make_state(chain.glow_shader, "glow");
        }
        if (chain.glow_state == nullptr) {
            destroy_chain();
            return;
        }
        info.gpu_effects = true;
        OA4_LOG_INFO("platform", "display effect shaders ready on GPU backend {}", info.gpu_driver);
    }

    // The effect that is drawn this frame for this presentation, or nullopt (plain draw).
    [[nodiscard]] std::optional<render::DisplayEffect> frame_effect(const render::Presentation& where) const {
        if (!have_request || !info.gpu_effects || switched_off || !requested.enabled() || where.dest.empty()) {
            return std::nullopt;
        }
        render::DisplayEffect e = requested;
        if (degraded) {
            e.cheap = true;
            e.mask = 0.0F;
            e.curvature = 0.0F;
        }
        if (where.curvature <= 0.0F) {
            e.curvature = 0.0F;  // this caller does not map the mouse through the warp
        }
        const render::Size grid = where.effect_grid.w > 0 ? where.effect_grid : where.logical;
        const float density = grid.w > 0 ? static_cast<float>(where.dest.w) / static_cast<float>(grid.w) : 1.0F;
        e = render::effect_for_density(e, density);
        if (requested.scanlines > 0.0F && e.scanlines <= 0.0F && !logged_density) {
            logged_density = true;
            OA4_LOG_INFO("platform",
                         "display effect: scanlines dropped, the picture is only {:.2f} window pixels per game pixel "
                         "(needs 2 or more)",
                         density);
        }
        return e.enabled() ? std::optional{e} : std::nullopt;
    }

    void update_status(const std::optional<render::DisplayEffect>& e) {
        status.requested = have_request && requested.enabled();
        status.active = e.has_value();
        status.cheap = degraded || (e && e->cheap);
        if (e) {
            const render::EffectPasses plan = render::effect_passes(*e);
            status.passes = 1 + (plan.mask ? 1 : 0) + (plan.glow ? 1 : 0);
        } else {
            status.passes = 0;
        }
        // Seeded from the request, not from the active frame: curvature alone only becomes active once the caller
        // maps the mouse through the warp (gate in frame_effect), which needs this value first.
        const bool can_warp = have_request && info.gpu_effects && !switched_off;
        status.curvature = render::mouse_curvature(requested, can_warp, degraded);
    }

    void ensure_mid(render::Size size) {
        if (chain.mid != nullptr && chain.mid_size == size) {
            return;
        }
        if (chain.mid != nullptr) {
            SDL_DestroyTexture(chain.mid);
            chain.mid = nullptr;
        }
        chain.mid = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, size.w, size.h);
        if (chain.mid == nullptr) {
            detail::warn_sdl_error("SDL_CreateTexture",
                                   std::format("effect target {}x{} max={}", size.w, size.h, info.max_texture_size));
            return;
        }
        chain.mid_size = size;
        // Linear: the glow pass takes bilinear taps; the one-to-one reads of the mask and the final copy do not change.
        if (!SDL_SetTextureBlendMode(chain.mid, SDL_BLENDMODE_NONE) ||
            !SDL_SetTextureScaleMode(chain.mid, SDL_SCALEMODE_LINEAR)) {
            detail::warn_sdl_error("SDL_SetTexture*Mode", "effect target");
        }
    }

    void ensure_small(render::Size size) {
        if (chain.small != nullptr && chain.small_size == size) {
            return;
        }
        if (chain.small != nullptr) {
            SDL_DestroyTexture(chain.small);
            chain.small = nullptr;
        }
        chain.small = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, size.w, size.h);
        if (chain.small == nullptr) {
            detail::warn_sdl_error("SDL_CreateTexture", std::format("glow target {}x{}", size.w, size.h));
            return;
        }
        chain.small_size = size;
        // Added over the picture (its colour modulation is the glow strength), upscaled with linear filtering.
        if (!SDL_SetTextureBlendMode(chain.small, SDL_BLENDMODE_ADD) ||
            !SDL_SetTextureScaleMode(chain.small, SDL_SCALEMODE_LINEAR)) {
            detail::warn_sdl_error("SDL_SetTexture*Mode", "glow target");
        }
    }

    // Draws the canvas texture through the effect passes; false = nothing (or not everything) was drawn, the caller
    // then draws it plainly. A failing pass switches the effect off for the session.
    bool draw_effect(const render::DisplayEffect& e, const render::Presentation& where, const SDL_FRect& dst,
                     SDL_Texture* src) {
        const render::EffectPasses plan = render::effect_passes(e);
        const render::Size grid = where.effect_grid.w > 0 ? where.effect_grid : where.logical;
        EffectUniforms u{};
        u.g0[0] = static_cast<float>(grid.w);
        u.g0[1] = static_cast<float>(grid.h);
        u.g0[2] = static_cast<float>(where.dest.w);
        u.g0[3] = static_cast<float>(where.dest.h);
        u.g1[0] = e.scanlines;
        u.g1[1] = e.mask;
        u.g1[2] = e.curvature * render::kMaxBarrel;
        u.g1[3] = e.vignette;
        u.g2[3] = e.soft_edge;
        // Both profiles darken by the scanline strength at their darkest and by half of it on average.
        u.g2[0] = half_gain(1.0F - e.scanlines / 2.0F);
        u.g2[2] = e.scan_profile == render::ScanProfile::row ? 1.0F : 0.0F;
        u.g2[1] = half_gain(1.0F - 0.4F * e.mask);
        if (!uniforms_valid || !(u == uniforms)) {
            if (!SDL_SetGPURenderStateFragmentUniforms(chain.scan_state, 0, &u, sizeof u) ||
                !SDL_SetGPURenderStateFragmentUniforms(chain.mask_state, 0, &u, sizeof u)) {
                fail_chain("uniforms");
                return false;
            }
            uniforms = u;
            uniforms_valid = true;
        }
        bool ok = true;
        if (plan.mask || plan.glow) {
            ensure_mid({where.dest.w, where.dest.h});
            ok = chain.mid != nullptr;
            const render::GlowGeometry gg = render::glow_geometry(where.dest.h, e.cheap);
            if (ok && plan.glow) {
                ensure_small({std::max(where.dest.w / gg.divisor, 1), std::max(where.dest.h / gg.divisor, 1)});
                ok = chain.small != nullptr;
                GlowUniforms gu{};
                std::copy(std::begin(u.g0), std::end(u.g0), std::begin(gu.g0));
                gu.g1[0] = static_cast<float>(gg.taps);
                gu.g1[1] = static_cast<float>(gg.divisor);
                gu.g1[2] = kGlowGain;
                if (ok && (!glow_uniforms_valid || !(gu == glow_uniforms))) {
                    ok = SDL_SetGPURenderStateFragmentUniforms(chain.glow_state, 0, &gu, sizeof gu);
                    glow_uniforms = gu;
                    glow_uniforms_valid = ok;
                }
            }
            if (ok) {
                const SDL_FRect whole{0.0F, 0.0F, static_cast<float>(where.dest.w), static_cast<float>(where.dest.h)};
                ok = SDL_SetRenderTarget(renderer, chain.mid) && SDL_SetGPURenderState(renderer, chain.scan_state) &&
                     SDL_RenderTexture(renderer, src, nullptr, &whole);
                SDL_SetGPURenderState(renderer, nullptr);
                if (ok && plan.glow) {
                    const SDL_FRect part{0.0F, 0.0F, static_cast<float>(chain.small_size.w),
                                         static_cast<float>(chain.small_size.h)};
                    ok = SDL_SetRenderTarget(renderer, chain.small) &&
                         SDL_SetGPURenderState(renderer, chain.glow_state) &&
                         SDL_RenderTexture(renderer, chain.mid, nullptr, &part);
                    SDL_SetGPURenderState(renderer, nullptr);
                }
                if (!SDL_SetRenderTarget(renderer, nullptr)) {
                    detail::warn_sdl_error("SDL_SetRenderTarget", "window");
                    ok = false;
                }
                if (ok && plan.mask) {
                    ok = SDL_SetGPURenderState(renderer, chain.mask_state) &&
                         SDL_RenderTexture(renderer, chain.mid, nullptr, &dst);
                    SDL_SetGPURenderState(renderer, nullptr);
                } else if (ok) {
                    ok = SDL_RenderTexture(renderer, chain.mid, nullptr, &dst);
                }
                if (ok && plan.glow) {
                    const auto level =
                        static_cast<std::uint8_t>(std::lround(std::clamp(e.glow, 0.0F, 1.0F) * kGlowMaxAdd * 255.0F));
                    ok = SDL_SetTextureColorMod(chain.small, level, level, level) &&
                         SDL_RenderTexture(renderer, chain.small, nullptr, &dst);
                }
            }
        } else {
            ok = SDL_SetGPURenderState(renderer, chain.scan_state) && SDL_RenderTexture(renderer, src, nullptr, &dst);
            SDL_SetGPURenderState(renderer, nullptr);
        }
        if (!ok) {
            fail_chain("draw");
        }
        return ok;
    }

    void fail_chain(const char* where) {
        detail::warn_sdl_error("display effect", std::format("{} on {}: effect switched off", where, info.gpu_driver));
        switched_off = true;
        status.reason = std::format("GPU pass failed ({}); effect off", where);
    }

    // Frame-time watchdog: the time between two presents is the frame time the player sees.
    void watch(std::chrono::steady_clock::time_point now) {
        const bool running = have_request && info.gpu_effects && !switched_off && requested.enabled();
        if (running && have_last_present) {
            const float ms = std::chrono::duration<float, std::milli>(now - last_present).count();
            switch (watchdog.feed(ms)) {
                case render::EffectWatchdog::Action::go_cheap:
                    OA4_LOG_WARN(
                        "platform",
                        "display effect: frames take {:.1f} ms on average (budget {:.1f} ms), switching to the "
                        "cheap preset",
                        watchdog.last_mean_ms(), requested.budget_ms);
                    degraded = true;
                    status.reason = "frames too slow: cheap preset";
                    watchdog.reset(true);
                    break;
                case render::EffectWatchdog::Action::switch_off:
                    OA4_LOG_WARN(
                        "platform",
                        "display effect: frames take {:.1f} ms on average (budget {:.1f} ms) even with the cheap "
                        "preset, switching the effect off",
                        watchdog.last_mean_ms(), requested.budget_ms);
                    switched_off = true;
                    status.reason = "frames too slow: effect off";
                    break;
                case render::EffectWatchdog::Action::none:
                    break;
            }
        }
        last_present = now;
        have_last_present = true;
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

namespace {
std::atomic<bool> g_windows_hidden{false};
}  // namespace

void set_windows_hidden(bool hidden) noexcept {
    g_windows_hidden = hidden;
}

bool windows_hidden() noexcept {
    const char* v = SDL_getenv("OA4_HIDE_WINDOWS");
    return g_windows_hidden.load() || (v != nullptr && *v != '\0' && std::string_view{v} != "0");
}

bool Window::hidden() const {
    return (SDL_GetWindowFlags(impl_->window) & SDL_WINDOW_HIDDEN) != 0;
}

Window::Window(const WindowOptions& options) : impl_(std::make_unique<Impl>()) {
    OA4_LOG_SCOPE("Window::Window", "title={} size={}x{} fullscreen={} vsync={}", options.title, options.size.w,
                  options.size.h, options.fullscreen, options.vsync);
    const render::Size size = (options.size.w > 0 && options.size.h > 0) ? options.size : automatic_window_size();
    SDL_WindowFlags flags = SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (options.hidden || windows_hidden()) {
        flags |= SDL_WINDOW_HIDDEN;
    }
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
    std::string renderer_note;
    bool renderer_note_silent = false;
    impl_->renderer = create_renderer(impl_->window, options.renderer, options.want_effects,
                                      options.hidden || windows_hidden(), renderer_note, renderer_note_silent);
    if (!renderer_note.empty()) {
        if (renderer_note_silent) {
            OA4_LOG_INFO("platform", "{}", renderer_note);
        } else {
            OA4_LOG_WARN("platform", "{}", renderer_note);
        }
    }
    if (impl_->renderer == nullptr) {
        detail::throw_sdl_error("SDL_CreateRenderer",
                                std::format("window={}x{} SDL_RENDER_DRIVER={}", size.w, size.h,
                                            text_or(SDL_GetHint(SDL_HINT_RENDER_DRIVER), "(auto)")));
    }
    impl_->want_gpu_palette = options.gpu_palette;
    impl_->info.name = text_or(SDL_GetRendererName(impl_->renderer), "?");
    impl_->info.max_texture_size = static_cast<std::int32_t>(SDL_GetNumberProperty(
        SDL_GetRendererProperties(impl_->renderer), SDL_PROP_RENDERER_MAX_TEXTURE_SIZE_NUMBER, 0));
    impl_->init_chain();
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

void Window::set_display_effect(const render::DisplayEffect& effect) {
    Impl& m = *impl_;
    if (m.have_request && m.requested == effect) {
        return;
    }
    const bool was_requested = m.have_request && m.requested.enabled();
    m.requested = effect;
    m.have_request = true;
    m.degraded = false;
    m.switched_off = false;
    m.status = {};
    m.status.requested = effect.enabled();
    m.uniforms_valid = false;
    m.have_last_present = false;
    m.watchdog = render::EffectWatchdog(effect.budget_ms);
    m.watchdog.reset(effect.cheap);
    if (!effect.enabled()) {
        if (was_requested) {
            OA4_LOG_INFO("platform", "display effect off");
        }
        return;
    }
    if (!m.info.gpu_effects) {
        m.status.reason = m.chain_error.empty() ? "no GPU effect support" : m.chain_error;
        OA4_LOG_WARN("platform", "display effect requested but not available, the picture stays plain: {}",
                     m.status.reason);
        return;
    }
    OA4_LOG_INFO("platform",
                 "display effect on: scanlines {:.2f}, mask {:.2f}, curvature {:.2f}, vignette {:.2f}, glow {:.2f}, "
                 "soft edge {:.2f}{} (GPU backend {}, "
                 "budget {:.0f} ms)",
                 effect.scanlines, effect.mask, effect.curvature, effect.vignette, effect.glow, effect.soft_edge,
                 effect.cheap ? ", cheap" : "", m.info.gpu_driver, effect.budget_ms);
}

const EffectStatus& Window::effect_status() const noexcept {
    return impl_->status;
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

Window::PresentTimes Window::last_present_times() const noexcept {
    return impl_->times;
}

void Window::set_bench_sync(bool enabled) {
    impl_->bench_sync = enabled;
}

bool Window::gpu_palette_ready() const noexcept {
    return impl_->info.gpu_palette && !impl_->pal.broken;
}

void Window::present_indexed(const IndexedFrame& frame, const render::Presentation& where) {
    Impl& m = *impl_;
    if (frame.pixels == nullptr || frame.base == nullptr) {
        throw PlatformError("present_indexed", "", "no frame or palette");
    }
    const render::Rect all{0, 0, frame.pixels->width(), frame.pixels->height()};
    const bool crop_ok =
        frame.crop.empty() || (render::intersect(frame.crop, all) == frame.crop && frame.prescale >= 1);
    const bool usable = gpu_palette_ready() && frame.regions.size() <= kMaxRegions && frame.pixels->width() > 0 &&
                        frame.pixels->height() > 0 && crop_ok;
    if (usable) {
        present_impl(nullptr, &frame, nullptr, where, nullptr);  // converts on the CPU itself if a GPU call fails
        return;
    }
    m.convert_indexed_cpu(frame);
    present_impl(&m.cpu_rgba, nullptr, nullptr, where, nullptr);
}

void Window::present(const render::Rgba32Image& canvas, const render::Presentation& where,
                     const std::vector<render::Rect>* changed) {
    present_impl(&canvas, nullptr, nullptr, where, changed);
}

bool Window::gpu_hd_pictures_ready() const noexcept {
    return gpu_hd_ready() && impl_->hd.pic_shader != nullptr;
}

bool Window::gpu_hd_ready() const noexcept {
    return gpu_palette_ready() && !impl_->hd.broken && impl_->hd.shader != nullptr;
}

void Window::present_hd(const HdGpuFrame& frame, const render::Presentation& where) {
    if (frame.canvas == nullptr || frame.map.canvas == nullptr || frame.map.palette == nullptr ||
        frame.map.reference == nullptr || !frame.fallback || frame.scale < 1) {
        throw PlatformError("present_hd", "", "incomplete HD frame");
    }
    present_impl(nullptr, nullptr, &frame, where, nullptr);
}

void Window::present_impl(const render::Rgba32Image* canvas_in, const IndexedFrame* indexed, const HdGpuFrame* hd_frame,
                          const render::Presentation& where, const std::vector<render::Rect>* changed) {
    static const render::Rgba32Image kNoCanvas{};
    const render::Rgba32Image& canvas = canvas_in != nullptr ? *canvas_in : kNoCanvas;
    const render::Size canvas_size = indexed != nullptr    ? Impl::indexed_out_size(*indexed)
                                     : hd_frame != nullptr ? render::Size{hd_frame->canvas->size.w * hd_frame->scale,
                                                                          hd_frame->canvas->size.h * hd_frame->scale}
                                                           : canvas.size;
    SDL_Renderer* r = impl_->renderer;
    using Clock = std::chrono::steady_clock;
    const auto ms_since = [](Clock::time_point a, Clock::time_point b) {
        return std::chrono::duration<double, std::milli>(b - a).count();
    };
    const auto t_start = Clock::now();
    auto t_up_start = t_start;
    auto t_uploaded = t_start;
    impl_->watch(std::chrono::steady_clock::now());
    // The opaque canvas covers the whole output when there are no bars around it: clearing first only costs a
    // full-screen fill (several ms at 4K on the software renderer) and changes no pixel.
    int out_w = 0;
    int out_h = 0;
    const bool has_canvas = canvas_size.w > 0 && canvas_size.h > 0 && !where.dest.empty();
    const bool covers = has_canvas && SDL_GetCurrentRenderOutputSize(r, &out_w, &out_h) && where.dest.x <= 0 &&
                        where.dest.y <= 0 && where.dest.x + where.dest.w >= out_w &&
                        where.dest.y + where.dest.h >= out_h;
    // Bars: the backdrop where one is set (title edge fill), else black.
    if (!covers && !(has_canvas && out_w > 0 && impl_->draw_backdrop(where.dest, out_w, out_h)) &&
        (!SDL_SetRenderDrawColor(r, 0, 0, 0, SDL_ALPHA_OPAQUE) || !SDL_RenderClear(r))) {
        detail::warn_sdl_error("SDL_RenderClear", impl_->info.name);
    }
    if (canvas_size.w > 0 && canvas_size.h > 0 && !where.dest.empty()) {
        if (indexed == nullptr && hd_frame == nullptr &&
            canvas.bytes.size() != canvas.pitch() * static_cast<std::size_t>(canvas.size.h)) {
            OA4_LOG_ERROR("platform", "canvas {}x{} has {} bytes, expected {}", canvas.size.w, canvas.size.h,
                          canvas.bytes.size(), canvas.pitch() * static_cast<std::size_t>(canvas.size.h));
            throw PlatformError("present", "", "canvas byte count does not match its size");
        }
        const std::optional<render::DisplayEffect> effect = impl_->frame_effect(where);
        impl_->update_status(effect);
        // Barrel distortion samples between source pixels: linear filtering keeps the curve smooth.
        t_up_start = Clock::now();
        const bool smooth = where.smooth || (effect && effect->curvature > 0.0F);
        SDL_Texture* source = nullptr;
        if (indexed != nullptr) {
            if (impl_->run_palette(*indexed, smooth)) {
                source = impl_->pal.target;
                if (!impl_->pal.logged) {
                    impl_->pal.logged = true;
                    OA4_LOG_INFO("platform", "first frame through the GPU palette lookup ({}x{}, {} region(s))",
                                 canvas_size.w, canvas_size.h, indexed->regions.size());
                }
            } else {
                // A GPU call failed: this frame (and all later ones) converts on the CPU.
                impl_->convert_indexed_cpu(*indexed);
                impl_->uploaded = nullptr;
            }
        }
        const render::Rgba32Image* cpu_picture = nullptr;  // the CPU window picture when the HD GPU pass is not used
        if (hd_frame != nullptr) {
            if (!impl_->hd.broken && impl_->run_hd(*hd_frame, smooth)) {
                source = impl_->hd.composite;
                if (!impl_->hd.logged) {
                    impl_->hd.logged = true;
                    OA4_LOG_INFO("platform", "first frame through the GPU HD recolouring ({}x{})", canvas_size.w,
                                 canvas_size.h);
                }
            } else {
                cpu_picture = &hd_frame->fallback();
                impl_->uploaded = nullptr;
                impl_->hd.uploaded_valid = false;
            }
        }
        t_uploaded = Clock::now();
        const render::Rgba32Image& rgba =
            indexed != nullptr ? impl_->cpu_rgba : (cpu_picture != nullptr ? *cpu_picture : canvas);
        if (source == nullptr) {
            impl_->ensure_texture(rgba.size, smooth);
            source = impl_->texture;
        }
        const render::Rgba32Image& img = rgba;
        if ((source == impl_->pal.target || source == impl_->hd.composite) && source != nullptr) {
            impl_->uploaded = nullptr;  // the canvas texture is not current
        } else {
            if (changed != nullptr && impl_->uploaded == &img) {
                // Only the changed parts of the image the texture already holds.
                const render::Rect all{0, 0, img.size.w, img.size.h};
                for (const render::Rect& c : *changed) {
                    const render::Rect part = render::intersect(c, all);
                    if (part.empty()) {
                        continue;
                    }
                    const SDL_Rect rect{part.x, part.y, part.w, part.h};
                    const std::uint8_t* first = img.bytes.data() + static_cast<std::size_t>(part.y) * img.pitch() +
                                                static_cast<std::size_t>(part.x) * 4;
                    if (!SDL_UpdateTexture(impl_->texture, &rect, first, static_cast<int>(img.pitch()))) {
                        detail::throw_sdl_error("SDL_UpdateTexture",
                                                std::format("part {},{} {}x{} of {}x{}", part.x, part.y, part.w, part.h,
                                                            img.size.w, img.size.h));
                    }
                }
            } else if (!SDL_UpdateTexture(impl_->texture, nullptr, img.bytes.data(), static_cast<int>(img.pitch()))) {
                detail::throw_sdl_error("SDL_UpdateTexture",
                                        std::format("{}x{} pitch {}", img.size.w, img.size.h, img.pitch()));
            }
            // A caller that passes `changed` keeps drawing into this image; any other present uploads in full.
            impl_->uploaded = changed != nullptr ? &img : nullptr;
        }
        const SDL_FRect dst{static_cast<float>(where.dest.x), static_cast<float>(where.dest.y),
                            static_cast<float>(where.dest.w), static_cast<float>(where.dest.h)};
        // Off means off: without an effect this is the one plain draw call of every build before #406.
        if (!(effect && impl_->draw_effect(*effect, where, dst, source)) &&
            !SDL_RenderTexture(r, source, nullptr, &dst)) {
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
    if (impl_->bench_sync) {
        const SDL_Rect one{0, 0, 1, 1};
        if (SDL_Surface* px = SDL_RenderReadPixels(r, &one)) {
            SDL_DestroySurface(px);
        }
    }
    const double upload_ms = ms_since(t_up_start, t_uploaded);
    impl_->times = {.upload_ms = upload_ms, .draw_ms = ms_since(t_start, Clock::now()) - upload_ms};
    if (!SDL_RenderPresent(r)) {
        detail::warn_sdl_error("SDL_RenderPresent", impl_->info.name);
    }
}

}  // namespace oa4::platform
