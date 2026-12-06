#pragma once
// Asset replacements from mod layers of the VFS (design docs/design/mod-api.md section 7, M8.5; player docs
// docs/modding/assets.md). A mod replaces an original asset by shipping a file at a fixed path:
//
//   pictures/<FILE>.png          a .256 or .LBM picture, e.g. pictures/OVER05.256.png
//   palettes/<FILE>/<bank>.png   one bank of a .COL file, e.g. palettes/PLT1.COL/3.png
//   palettes/<FILE>.png          a .PAL file, e.g. palettes/NEWS01.PAL.png
//   sprites/<SHEET>/<n>.png      sprite n (0..63) of a sheet, e.g. sprites/T01.X32/5.png (= sprite id 5)
//   fonts/<FILE>.png             a font as a sheet of 16 glyphs per row, e.g. fonts/ASC16L.M16.png
//   sounds/<FILE>.wav|.flac      a VOC sound, e.g. sounds/BEEP.VOC.wav (all .wav layers are tried before .flac)
//   hd/<k>x/pictures/... and hd/<k>x/sprites/...   HD art at k = 2..4 times the original size (D6 (b),
//                                docs/design/hd-art.md): indexed with the reference palette, or 8-bit RGB/RGBA
//
// Art rules (owner decision D6 (a), ArtPolicy::original_size_and_palette): an indexed PNG of exactly the original's
// size whose palette entries match the palette the asset is drawn with (compared at the VGA DAC's 6-bit precision, so
// both v * 4 and the widened 8-bit value pass); the PNG may carry fewer entries than 256 but every pixel must use an
// existing entry. Sprites: only index 0 may be transparent in tRNS (the original never draws index 0). Fonts: 1-bit
// (greyscale or indexed), value 1 = glyph pixel set. Sounds: PCM WAV 8/16 bit or CD-format FLAC, 1..2 channels,
// 4000..48000 Hz, at most kMaxSoundSeconds.
//
// The topmost layer with a valid file wins; a rejected file is logged at WARN in module "mods" with the mod, the file
// and the values (D5) and the next lower layer is tried, down to the original. Cosmetic content: these lookups see the
// layers mounted with kCosmeticContent (D3).

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/content/png_decode.hpp"
#include "oa4/content/vfs.hpp"
#include "oa4/formats/font.hpp"
#include "oa4/formats/hd_image.hpp"
#include "oa4/formats/indexed_image.hpp"
#include "oa4/formats/palette.hpp"
#include "oa4/formats/sprites.hpp"
#include "oa4/formats/voc.hpp"

namespace oa4::content {

// D6 (a): the art above. HD art (D6 (b), docs/design/hd-art.md) has its own paths and calls (hd_picture, hd_sprite)
// next to these, so this policy stays the only one for 1x art.
enum class ArtPolicy : std::uint8_t { original_size_and_palette };

inline constexpr std::uint32_t kMaxSoundSeconds = 600;

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct ReplacementSource {
    std::string mod{};            // layer id
    std::string layer{};          // layer label (mod, version, package)
    std::string path{};           // file inside the layer
    std::size_t layer_index = 0;  // position in the VFS (0 = bottom)
    [[nodiscard]] std::string to_string() const { return layer + ": " + path; }
};

struct HdArtReplacement {
    formats::HdImage image{};
    ReplacementSource source{};
};

// A parsed HD art path (hd/<k>x/pictures/<FILE>.png or hd/<k>x/sprites/T0<n>.X32/<i>.png).
struct HdArtPath {
    enum class Kind : std::uint8_t { picture, sprite };
    Kind kind = Kind::picture;
    std::int32_t scale = 0;
    std::string file{};         // picture: the original file name (upper case)
    std::size_t sprite_id = 0;  // sprite: (n - 1) * 64 + i
};

struct ImageReplacement {
    formats::IndexedImage image{};
    ReplacementSource source{};
};

struct PaletteReplacement {
    formats::Palette palette{};
    ReplacementSource source{};
};

struct SoundReplacement {
    formats::PcmSound sound{};
    ReplacementSource source{};
};

struct Rejection {
    ReplacementSource source{};
    std::string reason{};  // with the values
};
// NOLINTEND(readability-redundant-member-init)

[[nodiscard]] std::string picture_replacement_path(std::string_view file);
[[nodiscard]] std::string palette_replacement_path(std::string_view file, std::optional<std::size_t> bank);
[[nodiscard]] std::string sprite_replacement_path(std::size_t sprite_id);
[[nodiscard]] std::string font_replacement_path(std::string_view file);
[[nodiscard]] std::vector<std::string> sound_replacement_paths(std::string_view file);

// HD art (D6 (b)): the 1x path below hd/<scale>x/, scale formats::kMinArtScale..kMaxArtScale.
[[nodiscard]] std::string hd_picture_path(std::string_view file, std::int32_t scale);
[[nodiscard]] std::string hd_sprite_path(std::size_t sprite_id, std::int32_t scale);
// Parses a package path below hd/ (case-insensitive); nullopt for anything that is not an HD art path.
[[nodiscard]] std::optional<HdArtPath> parse_hd_art_path(std::string_view path);
// The checks of an HD PNG that need no original (mod validate): colour type, alpha only 0 or 255 (sprites) or 255
// (pictures), no colour key, both sides a multiple of `scale`, sprites 32 * scale wide, indices inside the palette.
[[nodiscard]] std::optional<std::string> check_hd_png(const DecodedPng& png, std::int32_t scale, bool sprite);
// Pixel budget of one HD PNG when the original is not at hand (mod validate): the full 640 x 480 screen at `scale`
// (a 4x full-screen picture is 2560 x 1920). Passed to decode_png so a crafted header is refused before inflating.
[[nodiscard]] constexpr std::uint64_t hd_art_pixel_budget(std::int32_t scale) noexcept {
    const auto k = static_cast<std::uint64_t>(scale < 1 ? 1 : scale);
    return std::uint64_t{640} * 480 * k * k;
}

class Replacements {
public:
    // `vfs` must outlive this object.
    explicit Replacements(const Vfs& vfs, ArtPolicy policy = ArtPolicy::original_size_and_palette)
        : vfs_(vfs), policy_(policy) {}

    // `original`: the picture as the game data has it; `palette`: the palette it is drawn with.
    [[nodiscard]] std::optional<ImageReplacement> picture(std::string_view file, const formats::IndexedImage& original,
                                                          const formats::Palette& palette);
    // `bank`: COL bank, nullopt for a .PAL file. `original` is the palette that would be used without a mod; a
    // replacement palette is an indexed PNG whose PLTE has all 256 entries (the image itself is not used).
    [[nodiscard]] std::optional<PaletteReplacement> palette(std::string_view file, std::optional<std::size_t> bank);
    [[nodiscard]] std::optional<ImageReplacement> sprite(std::size_t sprite_id, const formats::Sprite& original,
                                                         const formats::Palette& palette);
    // A replaced font keeps the original's name, variant and cell height.
    [[nodiscard]] std::optional<formats::BitmapFont> font(std::string_view file, const formats::BitmapFont& original,
                                                          ReplacementSource* source = nullptr);
    [[nodiscard]] std::optional<SoundReplacement> sound(std::string_view file);

    // HD art at `scale` (D6 (b), docs/design/hd-art.md): `original` is the original asset (the HD file must be
    // `scale` times its size), `reference` the palette it is drawn with (indexed art must match it like 1x art,
    // true-colour art is anchored to it). Layers below `min_layer` are not used: pass the layer_index of the 1x
    // replacement in use (0 without one), so a lower mod's HD art never shows over a higher mod's 1x art.
    [[nodiscard]] std::optional<HdArtReplacement> hd_picture(std::string_view file,
                                                             const formats::IndexedImage& original,
                                                             const formats::Palette& reference, std::int32_t scale,
                                                             std::size_t min_layer = 0);
    [[nodiscard]] std::optional<HdArtReplacement> hd_sprite(std::size_t sprite_id, const formats::Sprite& original,
                                                            const formats::Palette& reference, std::int32_t scale,
                                                            std::size_t min_layer = 0);

    [[nodiscard]] ArtPolicy policy() const noexcept { return policy_; }
    // Every rejection so far, in order (also logged).
    [[nodiscard]] const std::vector<Rejection>& rejections() const noexcept { return rejections_; }
    // Number of replacements handed out.
    [[nodiscard]] std::size_t used() const noexcept { return used_; }

private:
    // Tries the layers with `path` top to bottom: reads the file and calls `check`, which returns a reason to reject
    // it or nullopt to take it. Returns the source of the taken file.
    template <typename Check>
    std::optional<ReplacementSource> first_valid(std::string_view path, std::string_view what, Check check,
                                                 std::size_t min_layer = 0);
    std::optional<HdArtReplacement> hd_art(const std::string& path, const std::string& what,
                                           const formats::IndexedImage& original, const formats::Palette& reference,
                                           std::int32_t scale, bool sprite, std::size_t min_layer);
    void reject(const ReplacementSource& source, std::string reason);

    const Vfs& vfs_;
    ArtPolicy policy_;
    std::vector<Rejection> rejections_;
    std::size_t used_ = 0;
};

}  // namespace oa4::content
