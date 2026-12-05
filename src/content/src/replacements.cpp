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
            "greyscale PNG; pictures and sprites must be indexed (colour type 3) with the original's "
            "palette");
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

template <typename Check>
std::optional<ReplacementSource> Replacements::first_valid(std::string_view path, std::string_view what, Check check) {
    for (const VfsFile& f : vfs_.find_all(path)) {
        if (f.layer->id() == "base") {
            continue;  // the original itself is no replacement
        }
        const ReplacementSource source{.mod = f.layer->id(), .layer = f.layer->label(), .path = f.path};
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
