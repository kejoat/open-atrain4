#include "oa4/content/replacements.hpp"

#include <algorithm>
#include <array>
#include <exception>
#include <format>
#include <span>
#include <utility>

#include "oa4/content/edition.hpp"
#include "oa4/content/flac.hpp"
#include "oa4/content/png_decode.hpp"
#include "oa4/core/log.hpp"
#include "oa4/formats/wav.hpp"

namespace oa4::content {

namespace {

using formats::IndexedImage;
using formats::Palette;
using formats::Rgb;

constexpr std::uint64_t kMaxPalettePngPixels = std::uint64_t{1024} * 1024;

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

std::string font_metrics_path(std::string_view file) {
    return std::format("fonts/{}.json", upper(file));
}

std::vector<std::string> sound_replacement_paths(std::string_view file) {
    const std::string f = upper(file);
    return {std::format("sounds/{}.wav", f), std::format("sounds/{}.ogg", f), std::format("sounds/{}.flac", f)};
}

std::vector<std::string> music_replacement_paths(int number) {
    const int track = number + 1;
    return {std::format("music/TRACK{:02}.wav", track), std::format("music/TRACK{:02}.ogg", track),
            std::format("music/TRACK{:02}.flac", track)};
}

namespace {

constexpr std::array<GameFont, 4> kGameFonts{{
    {.file = "ASC16L.M16", .cell_height = 16, .glyph_count = 128},
    {.file = "ASC16S.M16", .cell_height = 16, .glyph_count = 128},
    {.file = "ASC08L.M08", .cell_height = 8, .glyph_count = 68},
    {.file = "ASC08S.M08", .cell_height = 8, .glyph_count = 68},
}};
constexpr std::uint32_t kGlyphsPerRow = 16;
constexpr std::uint32_t kSheetWidth = kGlyphsPerRow * formats::BitmapFont::kCellWidth;

bool cell_empty(const std::vector<std::uint8_t>& rows) {
    return std::ranges::all_of(rows, [](std::uint8_t r) { return r == 0; });
}

// Codes of the game's encoding a font of `glyph_count` glyphs holds and the converter knows.
std::vector<std::uint8_t> known_codes(const GameFont& font) {
    std::vector<std::uint8_t> out;
    for (std::uint32_t g = 0; g < font.glyph_count && g < 0xE0; ++g) {
        const auto code = static_cast<std::uint8_t>(formats::BitmapFont::kFirstCode + g);
        const std::string utf8 = formats::game_text_to_utf8(std::string(1, static_cast<char>(code)));
        if (utf8 != "\xEF\xBF\xBD") {  // U+FFFD: a code without a meaning in the game's texts
            out.push_back(code);
        }
    }
    return out;
}

}  // namespace

std::span<const GameFont> game_fonts() noexcept {
    return kGameFonts;
}

const GameFont* find_game_font(std::string_view file) noexcept {
    const std::string key = vfs_key(file);
    for (const GameFont& f : kGameFonts) {
        if (f.file == key) {
            return &f;
        }
    }
    return nullptr;
}

FontSheet read_font_sheet(std::span<const std::uint8_t> bytes, const FontMetrics* metrics, const GameFont& font,
                          const std::string& label) {
    const std::uint32_t cell_h = font.cell_height;
    if (cell_h == 0 || font.glyph_count == 0) {
        throw ContentError(std::format("{}: the font has no glyphs", label));
    }
    if (metrics != nullptr && metrics->cell_height != 0 && metrics->cell_height != cell_h) {
        throw ContentError(
            std::format("metrics cell_height {}, the game's {} has {}", metrics->cell_height, font.file, cell_h));
    }
    const std::uint32_t max_rows = (font.glyph_count + kGlyphsPerRow - 1) / kGlyphsPerRow;
    const DecodedPng png =
        decode_png(bytes, label,
                   {.width = kSheetWidth, .height = 0, .max_pixels = std::uint64_t{kSheetWidth} * max_rows * cell_h});
    if (png.bit_depth != 1) {
        throw ContentError(std::format("bit depth {}; a font sheet is a 1-bit PNG", png.bit_depth));
    }
    const std::uint32_t height = png.image.height;
    if (height == 0 || height % cell_h != 0 || height / cell_h > max_rows) {
        throw ContentError(
            std::format("size {} x {}; a sheet of {} is {} pixels wide and 1 to {} rows of {} pixels "
                        "high ({} to {} pixels)",
                        png.image.width, height, font.file, kSheetWidth, max_rows, cell_h, cell_h, max_rows * cell_h));
    }
    const std::uint32_t cells = height / cell_h * kGlyphsPerRow;
    const auto cell = [&](std::uint32_t c) {
        std::vector<std::uint8_t> rows(cell_h, 0);
        const std::uint32_t gx = c % kGlyphsPerRow * formats::BitmapFont::kCellWidth;
        const std::uint32_t gy = c / kGlyphsPerRow * cell_h;
        for (std::uint32_t y = 0; y < cell_h; ++y) {
            std::uint8_t bits = 0;
            for (std::uint32_t x = 0; x < formats::BitmapFont::kCellWidth; ++x) {
                if (png.image.pixels[std::size_t{gy + y} * kSheetWidth + gx + x] != 0) {
                    bits = static_cast<std::uint8_t>(bits | (0x80U >> x));
                }
            }
            rows[y] = bits;
        }
        return rows;
    };
    FontSheet out;
    if (metrics != nullptr && metrics->glyphs) {
        const std::string& chars = *metrics->glyphs;
        if (chars.size() > cells) {
            throw ContentError(std::format("metrics list {} characters, the sheet has {} cells", chars.size(), cells));
        }
        for (std::uint32_t c = 0; c < chars.size(); ++c) {
            const auto code = static_cast<std::uint8_t>(chars[c]);
            const auto glyph = static_cast<std::uint32_t>(code - formats::BitmapFont::kFirstCode);
            if (code < formats::BitmapFont::kFirstCode || glyph >= font.glyph_count) {
                throw ContentError(
                    std::format("metrics character {} (\"{}\") is not in the game's {} (codes 0x20 to "
                                "0x{:02X})",
                                c + 1, formats::game_text_to_utf8(chars.substr(c, 1)), font.file,
                                formats::BitmapFont::kFirstCode + font.glyph_count - 1));
            }
            if (!out.glyphs.emplace(glyph, cell(c)).second) {
                throw ContentError(
                    std::format("metrics list \"{}\" twice", formats::game_text_to_utf8(chars.substr(c, 1))));
            }
        }
        return out;
    }
    for (std::uint32_t c = 0; c < cells && c < font.glyph_count; ++c) {
        std::vector<std::uint8_t> rows = cell(c);
        if (c == 0 || !cell_empty(rows)) {
            out.glyphs.emplace(c, std::move(rows));
        }
    }
    return out;
}

std::vector<std::string> missing_characters(const FontSheet& sheet, const GameFont& font) {
    std::vector<std::string> out;
    for (const std::uint8_t code : known_codes(font)) {
        if (!sheet.glyphs.contains(static_cast<std::size_t>(code - formats::BitmapFont::kFirstCode))) {
            out.push_back(formats::game_text_to_utf8(std::string(1, static_cast<char>(code))));
        }
    }
    return out;
}

std::vector<std::string> missing_umlauts(const FontSheet& sheet, const GameFont& font) {
    std::vector<std::string> out;
    for (const char code : std::string_view{"fghi"}) {
        const auto glyph =
            static_cast<std::uint32_t>(static_cast<std::uint8_t>(code) - formats::BitmapFont::kFirstCode);
        if (glyph < font.glyph_count && !sheet.glyphs.contains(glyph)) {
            out.push_back(formats::game_text_to_utf8(std::string(1, code)));
        }
    }
    return out;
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
std::optional<ReplacementSource> Replacements::try_file(const VfsFile& f, std::string_view what, Check& check) {
    const ReplacementSource source{
        .mod = f.layer->id(), .layer = f.layer->label(), .path = f.path, .layer_index = f.layer_index};
    std::vector<std::uint8_t> bytes;
    if (const auto error = vfs_.read(f, bytes)) {
        reject(source, *error);
        return std::nullopt;
    }
    std::optional<std::string> problem;
    try {
        problem = check(std::span<const std::uint8_t>(bytes), source, f);
    } catch (const std::exception& e) {
        problem = e.what();
    }
    if (problem) {
        reject(source, std::move(*problem));
        return std::nullopt;
    }
    ++used_;
    OA4_LOG_INFO("mods", "{}: {} replaces {}", source.layer, source.path, what);
    return source;
}

template <typename Check>
std::optional<ReplacementSource> Replacements::first_valid(std::string_view path, std::string_view what, Check check,
                                                           std::size_t min_layer) {
    auto by_label = [&check](std::span<const std::uint8_t> bytes, const ReplacementSource& source, const VfsFile&) {
        return check(bytes, source.to_string());
    };
    for (const VfsFile& f : vfs_.find_all(path)) {
        if (f.layer->id() == "base") {
            continue;  // the original itself is no replacement
        }
        if (f.layer_index < min_layer) {
            OA4_LOG_DEBUG("mods", "{}: {} not used: a higher layer replaces {} at 1x", f.layer->label(), f.path, what);
            break;  // find_all is top to bottom: every further layer is lower too
        }
        if (auto source = try_file(f, what, by_label)) {
            return source;
        }
    }
    return std::nullopt;
}

std::vector<VfsFile> Replacements::candidates(const std::vector<std::string>& paths) const {
    std::vector<std::pair<std::size_t, VfsFile>> found;  // (preference, file)
    for (std::size_t i = 0; i < paths.size(); ++i) {
        for (VfsFile& f : vfs_.find_all(paths[i])) {
            if (f.layer->id() != "base") {
                found.emplace_back(i, std::move(f));
            }
        }
    }
    std::ranges::stable_sort(found, [](const auto& a, const auto& b) {
        return a.second.layer_index != b.second.layer_index ? a.second.layer_index > b.second.layer_index
                                                            : a.first < b.first;
    });
    std::vector<VfsFile> out;
    out.reserve(found.size());
    for (auto& [pref, f] : found) {
        out.push_back(std::move(f));
    }
    return out;
}

std::optional<ImageReplacement> Replacements::picture(std::string_view file, const IndexedImage& original,
                                                      const Palette& palette) {
    ImageReplacement out;
    auto source = first_valid(
        picture_replacement_path(file), file, [&](std::span<const std::uint8_t> bytes, const std::string& label) {
            DecodedPng png = decode_png(bytes, label, {.width = original.width, .height = original.height});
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
                        // Only the PLTE matters; the budget keeps a huge header from costing memory.
                        const DecodedPng png = decode_png(bytes, label, {.max_pixels = kMaxPalettePngPixels});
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
            DecodedPng png = decode_png(bytes, label, {.width = original.image.width, .height = original.image.height});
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
            // The size is checked against the header before anything is inflated (an HD PNG may be up to
            // 4096 x 4096 RGBA, 64 MiB, for a sprite of a few hundred pixels).
            const auto k = static_cast<std::uint32_t>(scale);
            DecodedPng png = decode_png(bytes, label, {.width = original.width * k, .height = original.height * k});
            if (auto problem = check_hd_png(png, scale, sprite)) {
                return problem;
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
                                                      const FontMetricsParser& parse_metrics,
                                                      ReplacementSource* source_out) {
    const std::string key = upper(file);
    GameFont font{.file = key,
                  .cell_height = original.cell_height(),
                  .glyph_count = static_cast<std::uint32_t>(original.glyph_count())};
    if (const GameFont* known = find_game_font(key); known != nullptr) {
        font.glyph_count = std::min(font.glyph_count, known->glyph_count);
    }
    const std::string metrics_path = font_metrics_path(key);
    FontSheet sheet;
    auto check = [&](std::span<const std::uint8_t> bytes, const ReplacementSource& source,
                     const VfsFile& f) -> std::optional<std::string> {
        std::optional<FontMetrics> metrics;
        for (const VfsFile& m : vfs_.find_all(metrics_path)) {
            if (m.layer != f.layer) {
                continue;  // metrics belong to the sheet of the same mod
            }
            if (!parse_metrics) {
                return std::format("{} cannot be read here", m.path);
            }
            std::vector<std::uint8_t> json;
            if (const auto error = vfs_.read(m, json)) {
                return std::format("{}: {}", m.path, *error);
            }
            try {
                metrics = parse_metrics(json, source.layer + ": " + m.path);
            } catch (const std::exception& e) {
                return std::format("{}: {}", m.path, e.what());
            }
        }
        sheet = read_font_sheet(bytes, metrics ? &*metrics : nullptr, font, source.to_string());
        return std::nullopt;
    };
    std::optional<ReplacementSource> source;
    for (const VfsFile& f : vfs_.find_all(font_replacement_path(key))) {
        if (f.layer->id() == "base") {
            continue;
        }
        if ((source = try_file(f, key, check))) {
            break;
        }
    }
    if (!source) {
        return std::nullopt;
    }
    if (source_out != nullptr) {
        *source_out = *source;
    }
    std::vector<std::uint8_t> rows;
    rows.reserve(original.glyph_count() * original.cell_height());
    std::size_t replaced = 0;
    for (std::size_t g = 0; g < original.glyph_count(); ++g) {
        const auto it = sheet.glyphs.find(g);
        const std::span<const std::uint8_t> glyph =
            it != sheet.glyphs.end() ? std::span<const std::uint8_t>(it->second) : original.glyph(g);
        rows.insert(rows.end(), glyph.begin(), glyph.end());
        if (it != sheet.glyphs.end()) {
            ++replaced;
        }
    }
    const std::vector<std::string> missing = missing_characters(sheet, font);
    if (!missing.empty()) {
        std::string list;
        for (const std::string& c : missing) {
            list += c;
        }
        OA4_LOG_INFO("mods", "{}: {} has {} glyph(s); the game font's are kept for {} character(s): {}", source->layer,
                     source->path, replaced, missing.size(), log::untrusted(list, 200));
    }
    return formats::BitmapFont(original.name(), original.variant(), original.cell_height(), std::move(rows));
}

std::optional<SoundReplacement> Replacements::sound(std::string_view file) {
    SoundReplacement out;
    auto check = [&out](std::span<const std::uint8_t> bytes, const ReplacementSource& source,
                        const VfsFile& f) -> std::optional<std::string> {
        const auto kind = sound_file_kind(f.path);
        if (!kind) {
            return std::string{"not a .wav, .ogg or .flac file"};
        }
        formats::PcmSound s = decode_sound_file(bytes, *kind, source.to_string());
        if (auto problem = check_sound(s)) {
            return problem;
        }
        out.sound = std::move(s);
        return std::nullopt;
    };
    for (const VfsFile& f : candidates(sound_replacement_paths(file))) {
        if (auto source = try_file(f, file, check)) {
            out.source = std::move(*source);
            return out;
        }
    }
    return std::nullopt;
}

std::optional<MusicFile> Replacements::music(int number) {
    MusicFile out;
    const std::string what = std::format("music {} (CD track {:02})", number, number + 1);
    auto check = [&out](std::span<const std::uint8_t> bytes, const ReplacementSource& /*source*/,
                        const VfsFile& f) -> std::optional<std::string> {
        const auto kind = sound_file_kind(f.path);
        if (!kind) {
            return std::string{"not a .wav, .ogg or .flac file"};
        }
        out.kind = *kind;
        out.bytes.assign(bytes.begin(), bytes.end());
        return std::nullopt;
    };
    for (const VfsFile& f : candidates(music_replacement_paths(number))) {
        if (auto source = try_file(f, what, check)) {
            out.source = std::move(*source);
            return out;
        }
    }
    return std::nullopt;
}

}  // namespace oa4::content
