#pragma once
// Asset replacements from mod layers of the VFS (design docs/design/mod-api.md section 7, M8.5; player docs
// docs/modding/assets.md). A mod replaces an original asset by shipping a file at a fixed path:
//
//   pictures/<FILE>.png          a .256 or .LBM picture, e.g. pictures/OVER05.256.png
//   palettes/<FILE>/<bank>.png   one bank of a .COL file, e.g. palettes/PLT1.COL/3.png
//   palettes/<FILE>.png          a .PAL file, e.g. palettes/NEWS01.PAL.png
//   sprites/<SHEET>/<n>.png      sprite n (0..63) of a sheet, e.g. sprites/T01.X32/5.png (= sprite id 5)
//   fonts/<FILE>.png             a font as a sheet of 16 glyphs per row, e.g. fonts/ASC16L.M16.png, optionally with
//   fonts/<FILE>.json            its metrics (cell height, the characters of the sheet); glyphs the sheet leaves out
//                                keep the game font's
//   sounds/<FILE>.wav|.ogg|.flac a VOC sound or message voice, e.g. sounds/BEEP.VOC.wav (per layer WAV, then Ogg, then
//                                FLAC)
//   music/TRACK<NN>.wav|.ogg|.flac  CD track NN (02..13) = music number NN - 1, e.g. music/TRACK02.ogg
//   hd/<k>x/pictures/... and hd/<k>x/sprites/...   HD art at k = 2..4 times the original size (D6 (b),
//                                docs/design/hd-art.md): indexed with the reference palette, or 8-bit RGB/RGBA
//
// Art rules (owner decision D6 (a), ArtPolicy::original_size_and_palette): an indexed PNG of exactly the original's
// size whose palette entries match the palette the asset is drawn with (compared at the VGA DAC's 6-bit precision, so
// both v * 4 and the widened 8-bit value pass); the PNG may carry fewer entries than 256 but every pixel must use an
// existing entry. Sprites: only index 0 may be transparent in tRNS (the original never draws index 0). Fonts: 1-bit
// (greyscale or indexed), value 1 = glyph pixel set, 128 pixels wide, whole rows of glyphs of the original's cell
// height. Sounds and music (sound_file.hpp): PCM WAV 8/16 bit, Ogg Vorbis or CD-format FLAC, 1..2 channels,
// 4000..48000 Hz, at most kMaxSoundSeconds; loudness is normalised by the player (app/audio).
//
// The topmost layer with a valid file wins; a rejected file is logged at WARN in module "mods" with the mod, the file
// and the values (D5) and the next lower layer is tried, down to the original. Cosmetic content: these lookups see the
// layers mounted with kCosmeticContent (D3).

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "oa4/content/png_decode.hpp"
#include "oa4/content/sound_file.hpp"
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

// A mod music file, read but not yet decoded (the game decodes music on a worker thread, decode_sound_file).
struct MusicFile {
    std::vector<std::uint8_t> bytes{};
    SoundFileKind kind = SoundFileKind::wav;
    ReplacementSource source{};
};

// The four fonts of the game (docs/spec/formats/fonts.md).
struct GameFont {
    std::string_view file;  // "ASC16L.M16"
    std::uint32_t cell_height = 0;
    std::uint32_t glyph_count = 0;  // codes 0x20 .. 0x20 + glyph_count - 1
};

// fonts/<FILE>.json, parsed by the mods module (mods::parse_font_metrics; the JSON reader lives there).
struct FontMetrics {
    std::uint32_t cell_height = 0;        // 0 = not given
    std::optional<std::string> glyphs{};  // the sheet's characters in order, game encoding (one byte each)
};
// Parses metrics bytes; throws (std::exception) with the reason and the values.
using FontMetricsParser = std::function<FontMetrics(std::span<const std::uint8_t> bytes, const std::string& label)>;

// The glyphs a sheet defines, by glyph number (code - 0x20), cell_height rows of 8 pixels each (MSB = left).
struct FontSheet {
    std::map<std::size_t, std::vector<std::uint8_t>> glyphs{};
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
[[nodiscard]] std::string font_metrics_path(std::string_view file);
// In the order a layer's files are preferred: .wav, .ogg, .flac.
[[nodiscard]] std::vector<std::string> sound_replacement_paths(std::string_view file);
// Music number n (1..12) = CD track n + 1: music/TRACK<NN>.wav|.ogg|.flac.
[[nodiscard]] std::vector<std::string> music_replacement_paths(int number);

[[nodiscard]] std::span<const GameFont> game_fonts() noexcept;
[[nodiscard]] const GameFont* find_game_font(std::string_view file) noexcept;
// Reads a font sheet for `font` (sheet rules above). Without metrics a glyph is defined when its cell has a pixel set
// (the space, glyph 0, always); with metrics "glyphs" exactly the listed characters are, in that order. Throws
// formats::FormatError / ContentError with the values (size, bit depth, too many cells, a character beyond the font).
[[nodiscard]] FontSheet read_font_sheet(std::span<const std::uint8_t> png, const FontMetrics* metrics,
                                        const GameFont& font, const std::string& label);
// The characters of the game's text encoding that `font` has but `sheet` does not define (UTF-8, code order): the game
// draws them with the game font's glyphs.
[[nodiscard]] std::vector<std::string> missing_characters(const FontSheet& sheet, const GameFont& font);
// The umlauts (Ä Ö Ü ß, codes f g h i) among them: only the 16-pixel fonts have umlaut glyphs.
[[nodiscard]] std::vector<std::string> missing_umlauts(const FontSheet& sheet, const GameFont& font);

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
    // A replaced font keeps the original's name, variant, cell height and glyph count; glyphs the sheet does not define
    // stay the original's (fallback). `metrics` parses fonts/<FILE>.json of the same layer (empty: a layer with a
    // metrics file is rejected).
    [[nodiscard]] std::optional<formats::BitmapFont> font(std::string_view file, const formats::BitmapFont& original,
                                                          const FontMetricsParser& metrics = {},
                                                          ReplacementSource* source = nullptr);
    // The topmost valid sound (per layer WAV, then Ogg, then FLAC), decoded and checked, not normalised.
    [[nodiscard]] std::optional<SoundReplacement> sound(std::string_view file);
    // The topmost readable music file for music number `number`; decoded and checked by the caller (a broken file
    // means the original track, logged there).
    [[nodiscard]] std::optional<MusicFile> music(int number);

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
    // One file of first_valid: read, check, count or reject.
    template <typename Check>
    std::optional<ReplacementSource> try_file(const VfsFile& f, std::string_view what, Check& check);
    // The files of `paths` in every layer, top layer first, within a layer in the order of `paths`.
    [[nodiscard]] std::vector<VfsFile> candidates(const std::vector<std::string>& paths) const;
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
