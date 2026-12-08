#include "oa4/world/map_data.hpp"

#include <algorithm>
#include <array>
#include <span>
#include <sstream>
#include <string_view>
#include <system_error>

#include "oa4/core/log.hpp"
#include "oa4/core/piece_layer.hpp"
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
constexpr FileSpec kVehicleFile{"AT.DAT", &MapFiles::at, kVehicleSlots* kVehicleRecordSize};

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
    const std::filesystem::path at = folder / std::string(kVehicleFile.name);
    std::error_code ec;
    if (std::filesystem::is_regular_file(at, ec)) {
        const formats::FileSource source(at);
        if (source.size() != kVehicleFile.size) {
            fail(at.string(), ": expected ", kVehicleFile.size, " bytes, found ", source.size());
        }
        files.at = source.read_vector(0, kVehicleFile.size);
    } else {
        OA4_LOG_WARN("world", "{}: no {}, the map has no vehicles", folder.string(), kVehicleFile.name);
    }
    return from_files(std::move(files), folder.string());
}

MapData MapData::from_files(MapFiles files, const std::string& origin) {
    const bool extended = !files.mx.empty();
    if (extended && files.mx.size() != kMapCells) {
        fail(origin, ": the unlimited catalogue's type layer has ", files.mx.size(), " bytes, expected ", kMapCells);
    }
    for (const FileSpec& spec : kFiles) {
        const std::size_t actual = (files.*(spec.member)).size();
        if (extended && spec.member == &MapFiles::db) {
            if (actual < spec.size || actual % kDbLevels != 0) {
                fail(origin, "/", spec.name, ": ", actual, " bytes are not whole rows of at least 512 cell types");
            }
            continue;
        }
        if (actual != spec.size) {
            fail(origin, "/", spec.name, ": expected ", spec.size, " bytes, found ", actual);
        }
    }
    if (files.at_extra.size() % kVehicleRecordSize != 0) {
        fail(origin, ": the extra vehicle records have ", files.at_extra.size(), " bytes, not whole records of ",
             kVehicleRecordSize);
    }
    if (!files.pieces.empty() && files.pieces.size() != kMapCells) {
        fail(origin, ": the piece layer has ", files.pieces.size(), " entries, expected ", kMapCells);
    }
    if (!files.at.empty() && files.at.size() != kVehicleFile.size) {
        fail(origin, "/", kVehicleFile.name, ": expected ", kVehicleFile.size, " bytes, found ", files.at.size());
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
    const unsigned ext = files_.mx.empty() ? 0U : static_cast<unsigned>(files_.mx[i]) << 9U;
    return static_cast<std::uint16_t>(static_cast<unsigned>(files_.mb[i]) + (static_cast<unsigned>(high) << 8U) + ext);
}

std::uint16_t MapData::track_entry(int x, int y) const {
    return static_cast<std::uint16_t>(mr_word(x, y) & 0x3FFU);
}

std::uint8_t MapData::height_raw(int x, int y) const {
    return files_.mh[index(x, y)];
}

int CornerHeights::min() const noexcept {
    return std::min(std::min(c[0], c[1]), std::min(c[2], c[3]));
}

int CornerHeights::max() const noexcept {
    return std::max(std::max(c[0], c[1]), std::max(c[2], c[3]));
}

CornerHeights MapData::corners(int x, int y) const {
    static_cast<void>(index(x, y));  // validates (x, y)
    const auto clamp = [](int v) { return std::clamp(v, 0, kMapSize - 1); };
    const auto h = [&](int cx, int cy) { return height_raw(clamp(cx), clamp(cy)) & 0x3F; };
    const int xs = x + (y & 1);
    return CornerHeights{{h(xs, y - 1), h(x, y), h(x + 1, y), h(xs, y + 1)}};
}

std::vector<VehicleCar> MapData::vehicle_cars() const {
    std::vector<VehicleCar> cars;
    if (files_.at.empty()) {
        return cars;
    }
    const std::size_t extra = files_.at_extra.size() / kVehicleRecordSize;  // #377: the records after AT's 52
    for (std::size_t slot = 0; slot < kVehicleSlots + extra; ++slot) {
        const std::uint8_t* base = slot < kVehicleSlots
                                       ? files_.at.data() + slot * kVehicleRecordSize
                                       : files_.at_extra.data() + (slot - kVehicleSlots) * kVehicleRecordSize;
        const std::span<const std::uint8_t> r(base, kVehicleRecordSize);
        if ((r[0] & 1U) == 0) {
            continue;
        }
        const std::size_t count = r[0x17] & 15U;
        if (count > kVehicleCarsMax) {
            OA4_LOG_WARN("world", "vehicle slot {} claims {} cars, only {} positions exist; drawing {}", slot, count,
                         kVehicleCarsMax, kVehicleCarsMax);
        }
        for (std::size_t j = 0; j < std::min(count, kVehicleCarsMax); ++j) {
            const unsigned sprite = 0x140U + r[0x27 + j];
            if (sprite > 0x19FU) {
                continue;
            }
            cars.push_back({.x = r[2 + 3 * j],
                            .y = r[3 + 3 * j],
                            .level = r[4 + 3 * j] & 15,
                            .sprite = static_cast<std::uint16_t>(sprite),
                            .model = r[1],
                            .slot = static_cast<int>(slot)});
        }
    }
    return cars;
}

std::uint8_t MapData::ma_raw(int x, int y) const {
    return files_.ma[index(x, y)];
}

std::uint8_t MapData::db_sprite(std::size_t type, int level) const {
    if (type >= cell_types() || level < 0 || level >= kDbLevels) {
        fail("DB.DAT has ", cell_types(), " cell types x ", kDbLevels, " levels, asked for type ", type, " level ",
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
    if (type >= cell_types()) {
        fail("cell (", x, ", ", y, ") has cell type ", type, " but DB.DAT only holds ", cell_types(), " types");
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
        const auto [px, py] = s.source == SpriteSource::cell_type ? piece_rule_cell(x, y, s.level) : std::pair{x, y};
        out.push_back({s.level, s.source, s.id, resolver.resolve(s.id, px, py, s.level, mr)});
    }
    return out;
}

std::pair<int, int> MapData::piece_rule_cell(int x, int y, int level) const {
    if (files_.pieces.empty()) {
        return {x, y};
    }
    const std::uint16_t e = files_.pieces[index(x, y)];
    if (!core::pieces::present(e) || core::pieces::level_of(e) != level) {
        return {x, y};
    }
    // The shift is stored in map coordinates: mirror the cell there and the result back.
    const int px = rotated_ ? kMapSize - 1 - x : x;
    const int py = rotated_ ? kMapSize - 1 - y : y;
    const core::pieces::MapCell r = core::pieces::rule_cell(px, py, level, e);
    return rotated_ ? std::pair{kMapSize - 1 - r.x, kMapSize - 1 - r.y} : std::pair{r.x, r.y};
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
    std::vector<std::size_t> counts(std::max(kTrackEntries, cell_types()), 0);
    for (int y = 0; y < kMapSize; ++y) {
        for (int x = 0; x < kMapSize; ++x) {
            ++counts[cell_type(x, y)];
        }
    }
    return counts;
}

}  // namespace oa4::world
