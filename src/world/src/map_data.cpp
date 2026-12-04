#include "oa4/world/map_data.hpp"

#include <array>
#include <sstream>
#include <string_view>
#include <system_error>

#include "oa4/core/log.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/formats/error.hpp"

namespace oa4::world {
namespace {

using oa4::formats::FormatError;

constexpr std::size_t kCellTypes = 512;
constexpr std::size_t kTrackEntries = 1024;

template <class... Parts>
[[noreturn]] void fail(const Parts&... parts) {
    std::ostringstream os;
    (os << ... << parts);
    throw FormatError(os.str());
}

struct FileSpec {
    std::string_view name;
    std::vector<std::uint8_t> MapFiles::* member;
    std::size_t size;
};

constexpr std::array<FileSpec, 8> kFiles{{
    {"MB.DAT", &MapFiles::mb, kMapCells},
    {"MR.DAT", &MapFiles::mr, kMapCells * 2},
    {"MH.DAT", &MapFiles::mh, kMapCells},
    {"MA.DAT", &MapFiles::ma, kMapCells},
    {"DB.DAT", &MapFiles::db, kCellTypes* kDbLevels},
    {"DR.DAT", &MapFiles::dr, kTrackEntries* kDrLevels},
    {"DC.DAT", &MapFiles::dc, 3072},
    {"AV.DAT", &MapFiles::av, 7168},
}};

// AV.DAT header fields (original/README.md).
constexpr std::size_t kAvYear = 0x06;
constexpr std::size_t kAvName = 0x20;
constexpr std::size_t kAvNameLength = 16;

std::uint16_t le16(const std::vector<std::uint8_t>& b, std::size_t at) {
    return static_cast<std::uint16_t>(b[at] | (b[at + 1] << 8U));
}

}  // namespace

MapData MapData::load(const std::filesystem::path& folder) {
    OA4_LOG_SCOPE("MapData::load", "folder={}", folder.string());
    MapFiles files;
    for (const FileSpec& spec : kFiles) {
        const std::filesystem::path path = folder / std::string(spec.name);
        std::error_code ec;
        if (!std::filesystem::is_regular_file(path, ec)) {
            fail(path.string(), ": file not found (a map or save folder needs ", spec.name, ", ", spec.size, " bytes)");
        }
        const formats::FileSource source(path);
        if (source.size() != spec.size) {
            fail(path.string(), ": expected ", spec.size, " bytes, found ", source.size());
        }
        files.*(spec.member) = source.read_vector(0, spec.size);
    }
    return from_files(std::move(files), folder.string());
}

MapData MapData::from_files(MapFiles files, const std::string& origin) {
    for (const FileSpec& spec : kFiles) {
        const std::size_t actual = (files.*(spec.member)).size();
        if (actual != spec.size) {
            fail(origin, "/", spec.name, ": expected ", spec.size, " bytes, found ", actual);
        }
    }
    return MapData(std::move(files));
}

std::size_t MapData::index(int x, int y) const {
    if (x < 0 || x >= kMapSize || y < 0 || y >= kMapSize) {
        fail("map cell (", x, ", ", y, ") is outside 0..", kMapSize - 1);
    }
    if (rotated_) {
        x = kMapSize - 1 - x;
        y = kMapSize - 1 - y;
    }
    return static_cast<std::size_t>(y) * kMapSize + static_cast<std::size_t>(x);
}

std::uint16_t MapData::mr_word(int x, int y) const {
    return le16(files_.mr, index(x, y) * 2);
}

std::uint16_t MapData::cell_type(int x, int y) const {
    const std::size_t i = index(x, y);
    const std::uint16_t high = static_cast<std::uint16_t>((le16(files_.mr, i * 2) >> 12U) & 3U);
    return static_cast<std::uint16_t>(files_.mb[i] + (high << 8U));
}

std::uint16_t MapData::track_entry(int x, int y) const {
    return static_cast<std::uint16_t>(mr_word(x, y) & 0x3FFU);
}

std::uint8_t MapData::height_raw(int x, int y) const {
    const std::size_t i = index(x, y);
    const std::size_t transposed = (i % kMapSize) * kMapSize + i / kMapSize;  // x*128+y
    return files_.mh[transposed];
}

std::uint8_t MapData::ma_raw(int x, int y) const {
    return files_.ma[index(x, y)];
}

std::uint8_t MapData::db_sprite(std::size_t type, int level) const {
    if (type >= kCellTypes || level < 0 || level >= kDbLevels) {
        fail("DB.DAT has ", kCellTypes, " cell types x ", kDbLevels, " levels, asked for type ", type, " level ",
             level);
    }
    return files_.db[type * kDbLevels + static_cast<std::size_t>(level)];
}

std::uint8_t MapData::dr_sprite(std::size_t entry, int level) const {
    if (entry >= kTrackEntries || level < 0 || level >= kDrLevels) {
        fail("DR.DAT has ", kTrackEntries, " track entries x ", kDrLevels, " levels, asked for entry ", entry,
             " level ", level);
    }
    return files_.dr[entry * kDrLevels + static_cast<std::size_t>(level)];
}

std::vector<CellSprite> MapData::sprites_at(int x, int y, bool hide_underground) const {
    const std::uint16_t type = cell_type(x, y);
    const std::uint16_t entry = track_entry(x, y);
    if (type >= kCellTypes) {
        fail("cell (", x, ", ", y, ") has cell type ", type, " but DB.DAT only holds ", kCellTypes, " types");
    }
    std::vector<CellSprite> out;
    const auto add = [&](int level, std::uint8_t id, SpriteSource source) {
        if (id != kNoSprite && !(hide_underground && id == kUndergroundSoil)) {
            out.push_back({level, id, source});
        }
    };
    for (int level = 0; level < kDbLevels; ++level) {
        add(level, db_sprite(type, level), SpriteSource::cell_type);
        if (level < kDrLevels) {
            add(level, dr_sprite(entry, level), SpriteSource::track);
        }
    }
    return out;
}

std::vector<ResolvedCellSprite> MapData::resolved_sprites_at(int x, int y, const SpriteResolver& resolver,
                                                             bool hide_underground) const {
    const std::uint16_t mr = mr_word(x, y);
    std::vector<ResolvedCellSprite> out;
    for (const CellSprite& s : sprites_at(x, y, hide_underground)) {
        out.push_back({s.level, s.source, s.id, resolver.resolve(s.id, x, y, s.level, mr)});
    }
    return out;
}

MapInfo MapData::info() const {
    MapInfo info;
    std::string name(files_.av.begin() + static_cast<std::ptrdiff_t>(kAvName),
                     files_.av.begin() + static_cast<std::ptrdiff_t>(kAvName + kAvNameLength));
    while (!name.empty() && (name.back() == ' ' || name.back() == '\0')) {
        name.pop_back();
    }
    info.name = std::move(name);
    info.year = le16(files_.av, kAvYear);
    info.month = le16(files_.av, kAvYear + 2);
    info.day = le16(files_.av, kAvYear + 4);
    info.hour = le16(files_.av, kAvYear + 6);
    return info;
}

std::vector<std::size_t> MapData::type_histogram() const {
    std::vector<std::size_t> counts(kTrackEntries, 0);
    for (int y = 0; y < kMapSize; ++y) {
        for (int x = 0; x < kMapSize; ++x) {
            ++counts[cell_type(x, y)];
        }
    }
    return counts;
}

}  // namespace oa4::world
