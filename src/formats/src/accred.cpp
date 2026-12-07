#include "oa4/formats/accred.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>

#include "bytes.hpp"
#include "detail.hpp"
#include "oa4/core/log.hpp"

namespace oa4::formats {

namespace {

constexpr std::size_t kVscTableField = 4;     // header u32: offset T of the sprite offset table
constexpr std::size_t kSpriteRowFraming = 5;  // 4 bytes in front of a row's pixels, 1 behind
constexpr std::size_t kSpriteRowLead = 4;
constexpr std::uint32_t kMaxSpriteSide = 1024;
constexpr std::size_t kMaxSprites = 64;

constexpr std::size_t kFontExeOffset = 0x33454;  // German and US CD builds (ACCRED.EXE is identical in all editions)
constexpr std::size_t kFontHeaderSize = 8;
constexpr std::size_t kGlyphRecordSize = 10;

// A font starting at `at`, or nothing when the records or a glyph's data leave the file or the header is wrong.
std::optional<FormFont> try_font(std::span<const std::uint8_t> b, std::size_t at) {
    if (at + kFontHeaderSize > b.size() || b[at] != 1 || b[at + 1] != 0) {
        return std::nullopt;
    }
    FormFont font;
    font.first = b[at + 2];
    font.last = b[at + 3];
    if (font.last < font.first) {
        return std::nullopt;
    }
    const std::size_t count = std::size_t{font.last} - font.first + 1;
    const std::size_t records = at + kFontHeaderSize;
    if (records + count * kGlyphRecordSize > b.size()) {
        return std::nullopt;
    }
    font.glyphs.resize(count);
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t r = records + i * kGlyphRecordSize;
        const std::uint32_t off = static_cast<std::uint32_t>(detail::le16(b, r)) |
                                  (static_cast<std::uint32_t>(detail::le16(b, r + 2)) << 16U);
        FormGlyph& g = font.glyphs[i];
        g.width = b[r + 4];
        g.height = b[r + 5];
        g.left = b[r + 6];
        g.top = b[r + 7];
        g.advance = b[r + 8];
        if (off == 0) {
            continue;  // no picture (the space)
        }
        const std::size_t size = std::size_t{g.width} * g.height;
        if (off < kFontHeaderSize + count * kGlyphRecordSize || at + off + size > b.size()) {
            return std::nullopt;
        }
        g.pixels.assign(b.begin() + static_cast<std::ptrdiff_t>(at + off),
                        b.begin() + static_cast<std::ptrdiff_t>(at + off + size));
    }
    return font;
}

}  // namespace

SwitchLibrary read_switch_vsc(const ByteSource& source) {
    const std::string& name = source.name();
    const std::uint64_t size = source.size();
    if (size < kVscTableField + 4) {
        detail::fail(name, ": ", size, " bytes are too short for a SWITCH.VSC header");
    }
    const std::vector<std::uint8_t> file = source.read_vector(0, static_cast<std::size_t>(size));
    const std::span<const std::uint8_t> b{file};
    const std::size_t table = detail::le16(b, kVscTableField);  // offsets are small: the high word is 0
    if (detail::le16(b, kVscTableField + 2) != 0 || table + 4 > b.size()) {
        detail::fail(name, ": sprite table offset ", detail::hex(table), " is outside the file (", b.size(), " bytes)");
    }
    const std::size_t first = detail::le16(b, table);
    // The table holds one u32 per sprite plus 2 padding bytes, so the first offset gives the count.
    if (first < 6 || (first - 2) % 4 != 0 || (first - 2) / 4 > kMaxSprites) {
        detail::fail(name, ": first sprite offset ", detail::hex(first), " at ", detail::hex(table),
                     " does not fit a sprite table");
    }
    const std::size_t count = (first - 2) / 4;
    SwitchLibrary lib;
    lib.sprites.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t at = table + std::size_t{detail::le16(b, table + i * 4)};
        if (at + 4 > b.size()) {
            detail::fail(name, ": sprite ", i, " header at ", detail::hex(at), " is outside the file");
        }
        SwitchSprite s;
        s.width = detail::le16(b, at);
        s.height = detail::le16(b, at + 2);
        if (s.width == 0 || s.height == 0 || s.width > kMaxSpriteSide || s.height > kMaxSpriteSide) {
            detail::fail(name, ": sprite ", i, " at ", detail::hex(at), " has the size ", s.width, "x", s.height);
        }
        const std::size_t stride = s.width + kSpriteRowFraming;
        if (at + 4 + stride * s.height > b.size()) {
            detail::fail(name, ": sprite ", i, " (", s.width, "x", s.height, " at ", detail::hex(at),
                         ") runs past the end of the file (", b.size(), " bytes)");
        }
        s.pixels.reserve(std::size_t{s.width} * s.height);
        for (std::uint32_t y = 0; y < s.height; ++y) {
            const std::size_t row = at + 4 + y * stride + kSpriteRowLead;
            s.pixels.insert(s.pixels.end(), b.begin() + static_cast<std::ptrdiff_t>(row),
                            b.begin() + static_cast<std::ptrdiff_t>(row + s.width));
        }
        lib.sprites.push_back(std::move(s));
    }
    OA4_LOG_DEBUG("formats", "{}: {} sprites", name, lib.sprites.size());
    return lib;
}

const FormGlyph* FormFont::glyph(std::uint8_t code) const noexcept {
    if (code < first || code > last) {
        return nullptr;
    }
    return &glyphs[std::size_t{code} - first];
}

int FormFont::text_width(std::string_view text) const noexcept {
    int total = 0;
    for (const char c : text) {
        if (const FormGlyph* g = glyph(static_cast<std::uint8_t>(c))) {
            total += g->advance + kSpacing;
        }
    }
    return total > 0 ? total - kSpacing : 0;
}

FormFont read_accred_font(const ByteSource& exe) {
    const std::vector<std::uint8_t> file = exe.read_vector(0, static_cast<std::size_t>(exe.size()));
    const std::span<const std::uint8_t> b{file};
    if (auto font = try_font(b, kFontExeOffset)) {
        return std::move(*font);
    }
    // Another build: look for the header (01 00, first code, last code) with a consistent record table.
    for (std::size_t at = 0; at + kFontHeaderSize < b.size(); ++at) {
        if (b[at] == 1 && b[at + 1] == 0 && b[at + 2] == 0x20 && b[at + 3] == 0xFF) {
            if (auto font = try_font(b, at)) {
                OA4_LOG_INFO("formats", "{}: text font found at {}", exe.name(), detail::hex(at));
                return std::move(*font);
            }
        }
    }
    detail::fail(exe.name(), ": no text font header (01 00 20 ff) with a valid glyph table found in ", b.size(),
                 " bytes");
}

}  // namespace oa4::formats
