#pragma once
// HD art in the game window (D6 (b), design docs/design/hd-art.md section 5). The 8-bit canvas stays the authority
// (picking, the Classic mode, screenshots of the canvas); HD art is shown in layers *under* it:
//
//   window:  [ map layer: the map view at art scale k_map ]  (opaque, clipped to the map view)
//            [ picture layer: HD pictures at art scale k_ui ]  (alpha 0 where no HD picture lies)
//            [ canvas: the 8-bit picture, alpha 0 where a layer shows ]
//
// A canvas pixel is made transparent only where the layer plane (ui/layer_plane.hpp) says the map or a picture with
// HD art drew it *and* the canvas still shows exactly what that layer drew there (so the cursor, hover highlights and
// anything drawn over the art without a tag stay visible). Palette effects are the canvas's: the screen palette, a
// window palette inside its areas (Börse) and the dimmed screen around it; true-colour pixels follow them with
// render::hd_pixel_colour. Without HD art nothing here runs and the canvas is converted as before.
#include <cstdint>
#include <span>
#include <vector>

#include "oa4/app/texts.hpp"
#include "oa4/formats/hd_image.hpp"
#include "oa4/formats/indexed_image.hpp"
#include "oa4/formats/palette.hpp"
#include "oa4/render/framebuffer.hpp"
#include "oa4/render/hd_canvas.hpp"
#include "oa4/render/hd_map.hpp"
#include "oa4/render/magnify.hpp"
#include "oa4/render/map_view.hpp"
#include "oa4/render/scaling.hpp"
#include "oa4/ui/layer_plane.hpp"

namespace oa4::app {

class GameMods;

// The cosmetic art of the game (pictures, sprites, palettes of the enabled mods, D3 (c)) as the game draws it.
// app/game_art.hpp implements it on the player's data; tests use fakes.
class ArtSource {
public:
    ArtSource() = default;
    ArtSource(const ArtSource&) = delete;
    ArtSource& operator=(const ArtSource&) = delete;
    ArtSource(ArtSource&&) = delete;
    ArtSource& operator=(ArtSource&&) = delete;
    virtual ~ArtSource() = default;

    // Mounts the cosmetic content of `mods` (nullptr: none) and replaces palettes, pictures and sprites in place:
    // pointers handed out before stay valid and show the new art. Never throws (problems are logged, D5).
    virtual void apply_mods(const GameMods* mods) = 0;
    // Bumped by every apply_mods.
    [[nodiscard]] virtual std::uint64_t generation() const noexcept = 0;
    // Art scales (2..4) with HD files for map sprites / pictures; empty without HD art.
    [[nodiscard]] virtual std::vector<std::int32_t> sprite_scales() const = 0;
    [[nodiscard]] virtual std::vector<std::int32_t> picture_scales() const = 0;
    // The HD sprites at `scale` (nullptr when none); valid until the next apply_mods.
    [[nodiscard]] virtual const render::HdSpriteSet* hd_sprites(std::int32_t scale) = 0;
    struct HdPicture {
        const formats::HdImage* image = nullptr;
        const formats::Palette* reference = nullptr;  // the palette true-colour pixels were anchored to
    };
    // HD art at `scale` of a picture this source handed out (looked up by address); {} when it has none.
    [[nodiscard]] virtual HdPicture hd_picture(const formats::IndexedImage& picture, std::int32_t scale) = 0;
    // The menu language for the mods' replacements of the game's own texts (A4.FMT, messages); true when the texts
    // changed (the screen must be drawn again). Default: no texts.
    virtual bool set_text_language(Language /*language*/) { return false; }
};

// The map view as the HD layer shows it.
// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct HdMapLayer {
    const render::HdCanvas* canvas = nullptr;        // null: no HD map
    const render::Framebuffer8* snapshot = nullptr;  // the 8-bit map picture of the HD canvas's area (origin 0, 0)
    render::Magnifier magnifier{};                   // map view on the canvas and magnification it was drawn with
    const formats::Palette* reference = nullptr;     // the sprites' reference palette (true colour)
    std::uint64_t version = 0;                       // changes with every new map picture
    // What changed between versions (null: unknown, a new version is converted in full).
    const render::HdMap* history = nullptr;
};

struct HdFrame {
    ui::LayerPlane* plane = nullptr;  // null: no HD layers at all
    HdMapLayer map{};
    std::int32_t picture_scale = 1;  // art scale of the pictures (1: none)
};

// The palettes of the canvas conversion (main.cpp convert_frame): `base` everywhere, `window` inside `window_areas`.
struct FramePalettes {
    const formats::Palette* base = nullptr;
    const formats::Palette* window = nullptr;
    std::vector<render::Rect> window_areas{};
};
// NOLINTEND(readability-redundant-member-init)

// One layer for platform::Window::present: an image, where it goes in window pixels and when it changed.
struct PresentedLayer {
    const render::Rgba32Image* image = nullptr;
    std::uint64_t version = 0;
    render::Rect dest{};  // the whole image, window pixels
    render::Rect clip{};  // visible part, window pixels
    bool blend = false;   // the image has transparent pixels
};

class HdComposer {
public:
    explicit HdComposer(ArtSource* art) : art_(art) {}

    // The canvas in RGBA like render::to_rgba32 with the palette regions; with HD layers in `frame` also the layer
    // images, and alpha 0 in `out` wherever a layer shows. Without layers the result equals the plain conversion.
    void compose(const render::Framebuffer8& canvas, const HdFrame& frame, const FramePalettes& palettes,
                 render::Rgba32Image& out);

    // The layers of the last compose() for presentation at `where` (bottom first; empty without HD art).
    [[nodiscard]] std::vector<PresentedLayer> layers(const render::Presentation& where) const;
    // The window picture of the last compose() at whole-number presentation `scale`: what platform::Window shows
    // when it draws layers() and then `canvas` (compose()'s `out`) over them, as one opaque image of canvas size x
    // scale. Kept between calls: only the tiles that changed since the last call (canvas pixels, layer pixels) are
    // drawn again, and `changed` lists them (image pixels; everything after a size, scale or palette change, or when
    // the last compose() was not flattened). Without layers the image is the canvas scaled up. Call it right after
    // compose(), before anything draws again (it reads the layer plane's tags).
    const render::Rgba32Image& flatten(const render::Rgba32Image& canvas, std::int32_t scale,
                                       std::vector<render::Rect>& changed);
    // The image of the last flatten().
    [[nodiscard]] const render::Rgba32Image& window_picture() const noexcept { return flat_; }
    [[nodiscard]] bool has_map() const noexcept { return map_on_; }
    [[nodiscard]] bool has_pictures() const noexcept { return pictures_on_; }
    [[nodiscard]] const render::Rgba32Image& map_image() const noexcept { return map_rgba_; }
    [[nodiscard]] const render::Rgba32Image& picture_image() const noexcept { return ui_rgba_; }
    // What the last compose() changed in the picture layer: the version before it, whether all of it (else `rect`, in
    // picture-layer pixels; empty = nothing).
    struct PictureChange {
        std::uint64_t base_version = 0;
        bool full = true;
        render::Rect rect{};
    };
    // GPU recolouring of the map layer (#454, platform::Window::present_hd): with it on, compose() leaves the map layer
    // alone (no CPU conversion into map_image()) and only keeps track of what the GPU has to take over; the map is
    // converted on the CPU when asked for (ensure_map_cpu(), compose() with it off). Palette changes need no upload
    // then.
    void set_gpu_map(bool on) noexcept { gpu_map_ = on; }
    struct GpuMap {
        const render::HdCanvas* canvas = nullptr;  // null: the last compose() has no GPU map layer
        const formats::Palette* reference = nullptr;
        std::uint64_t version = 0;
        std::uint64_t base_version = 0;  // `rects` are relative to this version
        bool full = true;                // upload everything
        std::vector<render::Rect> rects{};
        render::Rect view{};  // map view on the canvas
    };
    [[nodiscard]] const GpuMap& gpu_map() const noexcept { return gpu_; }
    // The palette the last compose() showed the map layer with (the GPU recolours with it).
    [[nodiscard]] const formats::Palette& base_palette() const noexcept { return last_base_; }
    // Window pixels per HD pixel of the map layer / of the picture layer at whole-number presentation `scale`.
    [[nodiscard]] std::int32_t map_px(std::int32_t scale) const noexcept {
        return std::max(scale * map_magnifier_.scale() / map_scale_, 1);
    }
    [[nodiscard]] std::int32_t picture_px(std::int32_t scale) const noexcept { return std::max(scale / ui_scale_, 1); }
    [[nodiscard]] std::uint64_t picture_version() const noexcept { return ui_out_; }
    [[nodiscard]] const PictureChange& picture_change() const noexcept { return ui_change_; }
    // Converts the map layer on the CPU after GPU frames, so that flatten() and layers() see it.
    void ensure_map_cpu();
    // GPU recolouring of the picture layer (#463, platform::Window::present_hd): with it on, compose() builds the layer
    // as palette-independent planes (index, true colour, selector byte, see platform::HdGpuPictures) instead of RGBA,
    // and a palette change rebuilds nothing. The RGBA layer is built on the CPU when asked for (ensure_pictures_cpu(),
    // compose() with it off).
    void set_gpu_pictures(bool on) noexcept { gpu_pictures_on_ = on; }
    struct GpuPictures {
        bool on = false;  // the last compose() has the picture layer as planes
        render::Size size{};
        std::span<const std::uint8_t> indices{};
        std::span<const std::uint32_t> colours{};
        std::uint64_t version = 0;
        PictureChange change{};  // what changed since change.base_version
        const formats::Palette* base = nullptr;
        const formats::Palette* window = nullptr;
        std::span<const formats::Palette* const> references{};
    };
    [[nodiscard]] GpuPictures gpu_pictures() const noexcept;
    // Builds the RGBA picture layer on the CPU after GPU frames (flatten() and layers() read it).
    void ensure_pictures_cpu();
    // Canvas pixels shown from a layer in the last compose() (tests, logs).
    [[nodiscard]] std::size_t hd_pixels() const noexcept { return hd_pixels_; }

private:
    // The picture layer in canvas rectangle `rect`: every pixel when `full`, else those whose tag changed.
    // `planes`: write the GPU planes (pic_idx_, pic_col_) instead of RGBA.
    void build_pictures(const render::Framebuffer8& canvas, const ui::LayerPlane& plane, const FramePalettes& palettes,
                        render::Rect rect, bool full, bool planes = false);
    // Index of `reference` in pic_refs_ (appended), or -1 when more than 32 are in use.
    int reference_id(const formats::Palette* reference);
    void flatten_rect(const render::Rgba32Image& canvas, render::Rect r);

    static constexpr std::int32_t kFlatTile = 16;  // canvas pixels per side of a flatten() tile

    ArtSource* art_ = nullptr;
    // Map layer.
    bool map_on_ = false;
    render::Rgba32Image map_rgba_;
    std::uint64_t map_version_ = 0;  // of the source picture converted last
    std::uint64_t map_out_ = 0;      // version handed to the window
    bool gpu_map_ = false;           // set_gpu_map
    bool map_cpu_stale_ = false;     // map_rgba_ lags behind the GPU's map: convert in full before it is used
    GpuMap gpu_{};
    bool gpu_have_ = false;  // gpu_ followed a previous version of the canvas
    render::Size gpu_size_{};
    render::Magnifier map_magnifier_{};
    std::int32_t map_scale_ = 1;
    formats::Palette map_palette_{};  // the palette map_rgba_ was converted with
    const formats::Palette* map_reference_ = nullptr;
    // Picture layer.
    bool pictures_on_ = false;
    render::Rgba32Image ui_rgba_;
    std::int32_t ui_scale_ = 1;
    bool gpu_pictures_on_ = false;       // set_gpu_pictures
    bool gpu_pictures_ = false;          // the last compose() made planes
    bool pic_cpu_stale_ = false;         // ui_rgba_ lags behind the planes: build it in full before it is used
    std::vector<std::uint8_t> pic_idx_;  // picture layer planes (GPU)
    std::vector<std::uint32_t> pic_col_;
    std::vector<const formats::Palette*> pic_refs_;
    const render::Framebuffer8* frame_canvas_ = nullptr;  // canvas of the last compose() (ensure_pictures_cpu)
    std::uint64_t ui_out_ = 0;
    PictureChange ui_change_{};
    std::uint64_t art_generation_ = 0;
    std::vector<ArtSource::HdPicture> by_tag_;     // per tag, for this frame
    std::vector<std::uint16_t> last_tags_;         // the plane's tags at the last picture build
    const ui::LayerPlane* last_plane_ = nullptr;   // the plane of the last picture build
    const ui::LayerPlane* frame_plane_ = nullptr;  // the plane of the last compose() (flatten reads its tags)
    std::uint64_t plane_generation_ = 0;
    // Palettes of the last frame (a change rebuilds the layers).
    formats::Palette last_base_{};
    formats::Palette last_window_{};
    std::vector<render::Rect> last_areas_;
    bool last_window_on_ = false;
    bool have_last_ = false;
    std::size_t hd_pixels_ = 0;
    // Window picture (flatten).
    render::Rgba32Image flat_;
    std::int32_t flat_scale_ = 0;
    bool flat_all_ = true;                     // everything is drawn again at the next flatten()
    bool flattened_ = true;                    // the last compose() was flattened
    std::vector<render::Rect> flat_dirty_;     // canvas rectangles whose layer pixels changed since the last flatten()
    std::vector<std::uint8_t> flat_tiles_;     // scratch: dirty tiles
    std::vector<std::int32_t> flat_pic_cols_;  // scratch: layer columns per window column (flatten_rect)
    std::vector<std::int32_t> flat_map_cols_;
    std::vector<std::uint8_t> last_canvas_;  // the canvas RGBA of the last flatten()
};

}  // namespace oa4::app
