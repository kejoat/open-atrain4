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

#include "oa4/content/vfs.hpp"
#include "oa4/formats/font.hpp"
#include "oa4/formats/indexed_image.hpp"
#include "oa4/formats/palette.hpp"
#include "oa4/formats/sprites.hpp"
#include "oa4/formats/voc.hpp"

namespace oa4::content {

// D6: (a) in M8. Larger or true-colour art after 1.0 becomes another policy (with an RGBA result next to the indexed
// one); callers pass the policy, so the asset interface does not change.
enum class ArtPolicy : std::uint8_t { original_size_and_palette };

inline constexpr std::uint32_t kMaxSoundSeconds = 600;

// NOLINTBEGIN(readability-redundant-member-init): GCC -Wmissing-field-initializers needs them for designated init
struct ReplacementSource {
    std::string mod{};    // layer id
    std::string layer{};  // layer label (mod, version, package)
    std::string path{};   // file inside the layer
    [[nodiscard]] std::string to_string() const { return layer + ": " + path; }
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

    [[nodiscard]] ArtPolicy policy() const noexcept { return policy_; }
    // Every rejection so far, in order (also logged).
    [[nodiscard]] const std::vector<Rejection>& rejections() const noexcept { return rejections_; }
    // Number of replacements handed out.
    [[nodiscard]] std::size_t used() const noexcept { return used_; }

private:
    // Tries the layers with `path` top to bottom: reads the file and calls `check`, which returns a reason to reject
    // it or nullopt to take it. Returns the source of the taken file.
    template <typename Check>
    std::optional<ReplacementSource> first_valid(std::string_view path, std::string_view what, Check check);
    void reject(const ReplacementSource& source, std::string reason);

    const Vfs& vfs_;
    ArtPolicy policy_;
    std::vector<Rejection> rejections_;
    std::size_t used_ = 0;
};

}  // namespace oa4::content
