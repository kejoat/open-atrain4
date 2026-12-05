#include "oa4/content/replacements.hpp"

#include <algorithm>
#include <exception>
#include <format>
#include <span>
#include <utility>

#include "oa4/content/flac.hpp"
#include "oa4/content/png_decode.hpp"
#include "oa4/core/log.hpp"
#include "oa4/formats/wav.hpp"

namespace oa4::content {

namespace {

using formats::IndexedImage;
using formats::Palette;
using formats::Rgb;

std::uint8_t to_6bit(std::uint8_t v) {
    return static_cast<std::uint8_t>((v * 63U + 127U) / 255U);
}

// An 8-bit PNG channel matches a 6-bit DAC value when it is v * 4 (+0..3) or the widened value.
bool channel_matches(std::uint8_t png, std::uint8_t reference) {
    const std::uint8_t want = to_6bit(reference);
    return (png >> 2U) == want || to_6bit(png) == want;
}

// Size, colour type, palette match and index range against the original picture (ArtPolicy (a)).
std::optional<std::string> check_indexed(const DecodedPng& png, std::uint32_t width, std::uint32_t height,
                                         const Palette& palette) {
    if (png.color_type != 3) {
        return std::format(
            "{} PNG; pictures and sprites at the original size must be indexed (colour type 3) with the original's "
            "palette (true colour is for HD art below hd/<k>x/)",
            png.true_colour() ? "true-colour" : "greyscale");
    }
    if (png.image.width != width || png.image.height != height) {
        return std::format("size {} x {}, the original is {} x {}", png.image.width, png.image.height, width, height);
    }
    if (png.palette.size() > Palette::kColors) {  // decode_png allows one PLTE of at most 256; kept as a guard
        return std::format("{} palette entries, at most {}", png.palette.size(), Palette::kColors);
    }
    for (std::size_t i = 0; i < png.palette.size(); ++i) {
        const Rgb& p = png.palette[i];
        const Rgb& r = palette.colors[i];
        if (!channel_matches(p.r, r.r) || !channel_matches(p.g, r.g) || !channel_matches(p.b, r.b)) {
            return std::format("palette entry {} is ({}, {}, {}), the original palette has ({}, {}, {})", i, p.r, p.g,
                               p.b, r.r, r.g, r.b);
        }
    }
    const auto max_it = std::ranges::max_element(png.image.pixels);
    if (max_it != png.image.pixels.end() && *max_it >= png.palette.size()) {
        return std::format("a pixel uses index {}, the PNG palette has only {} entries", *max_it, png.palette.size());
    }
    return std::nullopt;
}

std::string upper(std::string_view s) {
    return vfs_key(s);
}

}  // namespace

std::string picture_replacement_path(std::string_view file) {
    return std::format("pictures/{}.png", upper(file));
}

std::string palette_replacement_path(std::string_view file, std::optional<std::size_t> bank) {
    return bank ? std::format("palettes/{}/{}.png", upper(file), *bank) : std::format("palettes/{}.png", upper(file));
}

std::string sprite_replacement_path(std::size_t sprite_id) {
    return std::format("sprites/T{:02}.X32/{}.png", formats::TileDirectory::sheet_of(sprite_id) + 1,
                       sprite_id % formats::kSpritesPerSheet);
}

std::string font_replacement_path(std::string_view file) {
    return std::format("fonts/{}.png", upper(file));
}

std::vector<std::string> sound_replacement_paths(std::string_view file) {
    return {std::format("sounds/{}.wav", upper(file)), std::format("sounds/{}.flac", upper(file))};
}

void Replacements::reject(const ReplacementSource& source, std::string reason) {
    OA4_LOG_WARN("mods", "{}: {} rejected: {}; the next layer (or the original) is used", source.layer, source.path,
                 reason);
    rejections_.push_back({.source = source, .reason = std::move(reason)});
}

std::string hd_picture_path(std::string_view file, std::int32_t scale) {
    return std::format("hd/{}x/{}", scale, picture_replacement_path(file));
}

std::string hd_sprite_path(std::size_t sprite_id, std::int32_t scale) {
    return std::format("hd/{}x/{}", scale, sprite_replacement_path(sprite_id));
}

std::optional<HdArtPath> parse_hd_art_path(std::string_view path) {
    const std::string key = upper(path);
    // HD/<k>X/PICTURES/<FILE>.PNG or HD/<k>X/SPRITES/T0<n>.X32/<i>.PNG
    if (key.size() < 8 || !key.starts_with("HD/") || key[4] != 'X' || key[5] != '/' ||
        key[3] < '0' + formats::kMinArtScale || key[3] > '0' + formats::kMaxArtScale || !key.ends_with(".PNG")) {
        return std::nullopt;
    }
    HdArtPath out;
    out.scale = key[3] - '0';
    const std::string_view rest = std::string_view(key).substr(6, key.size() - 6 - 4);  // without ".PNG"
    if (rest.starts_with("PICTURES/")) {
        const std::string_view file = rest.substr(9);
        if (file.empty() || file.find('/') != std::string_view::npos) {
            return std::nullopt;
        }
        out.kind = HdArtPath::Kind::picture;
        out.file = std::string(file);
        return out;
    }
    // SPRITES/T0n.X32/i
    if (rest.size() < 17 || !rest.starts_with("SPRITES/T0") || rest.substr(11, 5) != ".X32/") {
        return std::nullopt;
    }
    const int sheet = rest[10] - '0';
    const std::string_view number = rest.substr(16);
    if (sheet < 1 || sheet > static_cast<int>(formats::kSpriteCount / formats::kSpritesPerSheet) || number.empty() ||
        number.size() > 2 || !std::ranges::all_of(number, [](char c) { return c >= '0' && c <= '9'; }) ||
        (number.size() == 2 && number[0] == '0')) {
        return std::nullopt;
    }
    std::size_t index = 0;
    for (const char c : number) {
        index = index * 10 + static_cast<std::size_t>(c - '0');
    }
    if (index >= formats::kSpritesPerSheet) {
        return std::nullopt;
    }
    out.kind = HdArtPath::Kind::sprite;
    out.sprite_id = static_cast<std::size_t>(sheet - 1) * formats::kSpritesPerSheet + index;
    return out;
}

std::optional<std::string> check_hd_png(const DecodedPng& png, std::int32_t scale, bool sprite) {
    if (png.color_type != 3 && !png.true_colour()) {
        return std::string{
            "greyscale PNG; HD art is indexed (colour type 3) with the reference palette or 8-bit RGB / RGBA"};
    }
    if (png.colour_key) {
        return std::string{"RGB PNG with a transparent colour (tRNS); use RGBA with alpha 0 for transparent pixels"};
    }
    if (scale < formats::kMinArtScale || scale > formats::kMaxArtScale) {
        return std::format("scale {}, allowed {}..{}", scale, formats::kMinArtScale, formats::kMaxArtScale);
    }
    const auto k = static_cast<std::uint32_t>(scale);
    if (png.image.width % k != 0 || png.image.height % k != 0) {
        return std::format("size {} x {} is not a multiple of the scale {}", png.image.width, png.image.height, k);
    }
    if (sprite && png.image.width != formats::kSpriteWidth * k) {
        return std::format("width {}; a sprite at {}x is {} pixels wide", png.image.width, k,
                           formats::kSpriteWidth * k);
    }
    if (png.true_colour()) {
        for (std::size_t i = 3; i < png.rgba.size(); i += 4) {
            const std::uint8_t a = png.rgba[i];
            if (a == 255 || (a == 0 && sprite)) {
                continue;
            }
            const std::size_t pixel = i / 4;
            return std::format(
                "pixel ({}, {}) has alpha {}; {}", pixel % png.image.width, pixel / png.image.width, a,
                sprite ? "only 0 (transparent) and 255 are allowed" : "pictures are opaque (alpha 255 everywhere)");
        }
        return std::nullopt;
    }
    const auto max_it = std::ranges::max_element(png.image.pixels);
    if (max_it != png.image.pixels.end() && *max_it >= png.palette.size()) {
        return std::format("a pixel uses index {}, the PNG palette has only {} entries", *max_it, png.palette.size());
    }
    const std::size_t first_alpha = sprite ? 1 : 0;
    for (std::size_t i = first_alpha; i < png.alpha.size(); ++i) {
        if (png.alpha[i] != 255) {
            return std::format("palette index {} has alpha {}; {}", i, png.alpha[i],
                               sprite ? "only index 0 is transparent in a sprite" : "pictures are opaque");
        }
    }
    return std::nullopt;
}

template <typename Check>
std::optional<ReplacementSource> Replacements::first_valid(std::string_view path, std::string_view what, Check check,
                                                           std::size_t min_layer) {
    for (const VfsFile& f : vfs_.find_all(path)) {
        if (f.layer->id() == "base") {
            continue;  // the original itself is no replacement
        }
        if (f.layer_index < min_layer) {
            OA4_LOG_DEBUG("mods", "{}: {} not used: a higher layer replaces {} at 1x", f.layer->label(), f.path, what);
            break;  // find_all is top to bottom: every further layer is lower too
        }
        const ReplacementSource source{
            .mod = f.layer->id(), .layer = f.layer->label(), .path = f.path, .layer_index = f.layer_index};
        std::vector<std::uint8_t> bytes;
        if (const auto error = vfs_.read(f, bytes)) {
            reject(source, *error);
            continue;
        }
        std::optional<std::string> problem;
        try {
            problem = check(std::span<const std::uint8_t>(bytes), source.to_string());
        } catch (const std::exception& e) {
            problem = e.what();
        }
        if (problem) {
            reject(source, std::move(*problem));
            continue;
        }
        ++used_;
        OA4_LOG_INFO("mods", "{}: {} replaces {}", source.layer, source.path, what);
        return source;
    }
    return std::nullopt;
}

std::optional<ImageReplacement> Replacements::picture(std::string_view file, const IndexedImage& original,
                                                      const Palette& palette) {
    ImageReplacement out;
    auto source = first_valid(picture_replacement_path(file), file,
                              [&](std::span<const std::uint8_t> bytes, const std::string& label) {
                                  DecodedPng png = decode_png(bytes, label);
                                  auto problem = check_indexed(png, original.width, original.height, palette);
                                  if (!problem) {
                                      out.image = std::move(png.image);
                                  }
                                  return problem;
                              });
    if (!source) {
        return std::nullopt;
    }
    out.source = std::move(*source);
    return out;
}

std::optional<PaletteReplacement> Replacements::palette(std::string_view file, std::optional<std::size_t> bank) {
    PaletteReplacement out;
    const std::string what = bank ? std::format("{} bank {}", file, *bank) : std::string(file);
    auto source =
        first_valid(palette_replacement_path(file, bank), what,
                    [&](std::span<const std::uint8_t> bytes, const std::string& label) -> std::optional<std::string> {
                        const DecodedPng png = decode_png(bytes, label);
                        if (png.color_type != 3 || png.palette.size() != Palette::kColors) {
                            return std::format(
                                "a palette must be an indexed PNG with 256 palette entries; "
                                "this one has colour type {} and {} entries",
                                png.color_type, png.palette.size());
                        }
                        for (std::size_t i = 0; i < Palette::kColors; ++i) {
                            const Rgb& p = png.palette[i];
                            // The VGA DAC has 6 bits per channel.
                            out.palette.colors[i] = {.r = formats::expand_6bit(to_6bit(p.r)),
                                                     .g = formats::expand_6bit(to_6bit(p.g)),
                                                     .b = formats::expand_6bit(to_6bit(p.b))};
                        }
                        return std::nullopt;
                    });
    if (!source) {
        return std::nullopt;
    }
    out.source = std::move(*source);
    return out;
}

std::optional<ImageReplacement> Replacements::sprite(std::size_t sprite_id, const formats::Sprite& original,
                                                     const Palette& palette) {
    ImageReplacement out;
    auto source = first_valid(
        sprite_replacement_path(sprite_id), std::format("sprite {}", sprite_id),
        [&](std::span<const std::uint8_t> bytes, const std::string& label) -> std::optional<std::string> {
            DecodedPng png = decode_png(bytes, label);
            if (auto problem = check_indexed(png, original.image.width, original.image.height, palette)) {
                return problem;
            }
            for (std::size_t i = 1; i < png.alpha.size(); ++i) {
                if (png.alpha[i] != 255) {
                    return std::format("palette index {} has alpha {}; only index 0 is transparent in a sprite", i,
                                       png.alpha[i]);
                }
            }
            out.image = std::move(png.image);
            return std::nullopt;
        });
    if (!source) {
        return std::nullopt;
    }
    out.source = std::move(*source);
    return out;
}

std::optional<HdArtReplacement> Replacements::hd_art(const std::string& path, const std::string& what,
                                                     const IndexedImage& original, const Palette& reference,
                                                     std::int32_t scale, bool sprite, std::size_t min_layer) {
    if (scale < formats::kMinArtScale || scale > formats::kMaxArtScale) {
        return std::nullopt;  // no such paths
    }
    HdArtReplacement out;
    auto source = first_valid(
        path, what,
        [&](std::span<const std::uint8_t> bytes, const std::string& label) -> std::optional<std::string> {
            if (original.width == 0 || original.height == 0) {
                return std::string{"the original is empty (nothing is drawn there)"};
            }
            DecodedPng png = decode_png(bytes, label);
            if (auto problem = check_hd_png(png, scale, sprite)) {
                return problem;
            }
            const auto k = static_cast<std::uint32_t>(scale);
            if (png.image.width != original.width * k || png.image.height != original.height * k) {
                return std::format("size {} x {}; at {}x the original's {} x {} is {} x {}", png.image.width,
                                   png.image.height, k, original.width, original.height, original.width * k,
                                   original.height * k);
            }
            if (png.true_colour()) {
                out.image =
                    formats::make_hd_image(png.image.width, png.image.height, png.rgba, reference, scale, sprite);
                return std::nullopt;
            }
            if (auto problem = check_indexed(png, png.image.width, png.image.height, reference)) {
                return problem;
            }
            out.image = formats::make_hd_image(png.image, scale);
            return std::nullopt;
        },
        min_layer);
    if (!source) {
        return std::nullopt;
    }
    out.source = std::move(*source);
    return out;
}

std::optional<HdArtReplacement> Replacements::hd_picture(std::string_view file, const IndexedImage& original,
                                                         const Palette& reference, std::int32_t scale,
                                                         std::size_t min_layer) {
    return hd_art(hd_picture_path(file, scale), std::format("{} at {}x", file, scale), original, reference, scale,
                  false, min_layer);
}

std::optional<HdArtReplacement> Replacements::hd_sprite(std::size_t sprite_id, const formats::Sprite& original,
                                                        const Palette& reference, std::int32_t scale,
                                                        std::size_t min_layer) {
    return hd_art(hd_sprite_path(sprite_id, scale), std::format("sprite {} at {}x", sprite_id, scale), original.image,
                  reference, scale, true, min_layer);
}

std::optional<formats::BitmapFont> Replacements::font(std::string_view file, const formats::BitmapFont& original,
                                                      ReplacementSource* source_out) {
    constexpr std::uint32_t kPerRow = 16;
    const std::uint32_t cell_w = formats::BitmapFont::kCellWidth;
    const std::uint32_t cell_h = original.cell_height();
    const auto glyphs = static_cast<std::uint32_t>(original.glyph_count());
    const std::uint32_t sheet_w = kPerRow * cell_w;
    const std::uint32_t sheet_h = (glyphs + kPerRow - 1) / kPerRow * cell_h;
    std::vector<std::uint8_t> rows;
    auto source = first_valid(
        font_replacement_path(file), file,
        [&](std::span<const std::uint8_t> bytes, const std::string& label) -> std::optional<std::string> {
            const DecodedPng png = decode_png(bytes, label);
            if (png.bit_depth != 1) {
                return std::format("bit depth {}; a font sheet is a 1-bit PNG", png.bit_depth);
            }
            if (png.image.width != sheet_w || png.image.height != sheet_h) {
                return std::format("size {} x {}; {} glyphs of {} x {} in rows of {} need {} x {}", png.image.width,
                                   png.image.height, glyphs, cell_w, cell_h, kPerRow, sheet_w, sheet_h);
            }
            rows.assign(std::size_t{glyphs} * cell_h, 0);
            for (std::uint32_t g = 0; g < glyphs; ++g) {
                const std::uint32_t gx = g % kPerRow * cell_w;
                const std::uint32_t gy = g / kPerRow * cell_h;
                for (std::uint32_t y = 0; y < cell_h; ++y) {
                    std::uint8_t bits = 0;
                    for (std::uint32_t x = 0; x < cell_w; ++x) {
                        if (png.image.pixels[std::size_t{gy + y} * sheet_w + gx + x] != 0) {
                            bits = static_cast<std::uint8_t>(bits | (0x80U >> x));
                        }
                    }
                    rows[std::size_t{g} * cell_h + y] = bits;
                }
            }
            return std::nullopt;
        });
    if (!source) {
        return std::nullopt;
    }
    if (source_out != nullptr) {
        *source_out = *source;
    }
    return formats::BitmapFont(original.name(), original.variant(), cell_h, std::move(rows));
}

std::optional<SoundReplacement> Replacements::sound(std::string_view file) {
    SoundReplacement out;
    for (const std::string& path : sound_replacement_paths(file)) {
        const bool flac = path.ends_with(".flac");
        auto source = first_valid(
            path, file,
            [&](std::span<const std::uint8_t> bytes, const std::string& label) -> std::optional<std::string> {
                formats::PcmSound s;
                if (flac) {
                    // CD format: 16-bit stereo 44.1 kHz; the cap stops a "FLAC bomb" before it fills the memory.
                    const std::vector<std::uint8_t> pcm =
                        decode_flac(bytes, std::uint64_t{kMaxSoundSeconds + 1} * kCdSampleRate);
                    s.sample_rate = kCdSampleRate;
                    s.channels = 2;
                    s.samples.resize(pcm.size() / 2);
                    for (std::size_t i = 0; i < s.samples.size(); ++i) {
                        s.samples[i] =
                            static_cast<std::int16_t>(static_cast<std::uint16_t>(pcm[i * 2] | (pcm[i * 2 + 1] << 8U)));
                    }
                } else {
                    s = formats::read_wav(bytes, label);
                }
                if (s.sample_rate < 4000 || s.sample_rate > 48000) {
                    return std::format("{} Hz, allowed 4000..48000", s.sample_rate);
                }
                const std::size_t frames = s.samples.size() / s.channels;
                if (frames == 0) {
                    return std::string{"no samples"};
                }
                if (frames / s.sample_rate > kMaxSoundSeconds) {
                    return std::format("{} s long, at most {} s", frames / s.sample_rate, kMaxSoundSeconds);
                }
                out.sound = std::move(s);
                return std::nullopt;
            });
        if (source) {
            out.source = std::move(*source);
            return out;
        }
    }
    return std::nullopt;
}

}  // namespace oa4::content
