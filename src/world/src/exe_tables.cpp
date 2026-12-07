#include "oa4/world/exe_tables.hpp"

#include <algorithm>
#include <array>
#include <sstream>
#include <string_view>
#include <utility>

#include "oa4/core/log.hpp"
#include "oa4/core/sha256.hpp"
#include "oa4/formats/error.hpp"

namespace oa4::world {
namespace {

using oa4::formats::FormatError;

template <class... Parts>
[[noreturn]] void fail(const Parts&... parts) {
    std::ostringstream os;
    (os << ... << parts);
    throw FormatError(os.str());
}

constexpr auto kExeSize = static_cast<std::size_t>(kSupportedExeSize);
constexpr std::string_view kExeSha256 = kSupportedExeSha256;
constexpr std::size_t kDsToFile = 0x64440 + 0x5E00;  // DS offset -> file offset

// DGROUP offsets from maps.md. The mode table is indexed by id with base 0x35DC.
constexpr std::size_t kModeBase = 0x35DC;
constexpr std::size_t kFootprints = 0x3714;
constexpr std::size_t kPieces = 0x355C;
constexpr std::size_t kPiecesEnd = kFootprints;  // the piece words end where the footprint bytes begin

std::uint16_t le16(std::span<const std::uint8_t> b, std::size_t at) {
    return static_cast<std::uint16_t>(b[at] | (b[at + 1] << 8U));
}

// Map-view tables (maps.md); DGROUP offsets.
constexpr std::size_t kTrackKind = 0x1D32;
constexpr std::size_t kKindContinues = 0x3374;
constexpr std::size_t kTerrainIds = 0x3382;
constexpr std::size_t kWaterRows = 0x3094 + 2 * 4 * 0x70;  // first entry used: id 0x70, f = 0
constexpr std::size_t kTowers = 0x01FE;
constexpr std::size_t kRoofGrowing = 0x3328;
constexpr std::size_t kRoofDone = 0x334C;
constexpr std::size_t kSlopeShape = 0x4524;
constexpr std::size_t kShapeY = 0x44DC;
constexpr std::size_t kShapeHeight = 0x441E;
constexpr std::size_t kWallLeft = 0x444C;
constexpr std::size_t kWallRight = 0x4456;
constexpr std::size_t kWallBottom = 0x4460;
constexpr std::size_t kSlopeColours = 0x4556;
constexpr std::size_t kSlopeColourIndex = 0x462E;
constexpr std::size_t kSeasonShift = 0x0EE2;
constexpr std::size_t kCarColour = 0x42;
constexpr std::size_t kRecolourLow = 0x4680;
constexpr std::size_t kRecolourHigh = 0x46B0;
constexpr std::size_t kHalfShapeY = 0x4500;
constexpr std::size_t kRotateRemap = 0x3454;  // ..0x3547

// Satellite map tables (maps.md "Satellite map"); the per-stage bytes are indexed with the stage 1..3.
constexpr std::size_t kSatColour = 0x499E;
constexpr std::size_t kSatWidth = 0x489C;
constexpr std::size_t kSatStep = 0x4898;
constexpr std::size_t kSatLeft = 0x4890;
constexpr std::size_t kSatRight = 0x4894;

template <class T, std::size_t N>
void read_words(std::span<const std::uint8_t> exe, std::size_t file_offset, std::array<T, N>& out) {
    for (std::size_t i = 0; i < N; ++i) {
        out[i] = static_cast<T>(le16(exe, file_offset + 2 * i));
    }
}

// The renderer indexes other tables with these values; reject a table that would make it read outside them.
void check_view_tables(const ViewTables& v, const std::string& name) {
    for (std::size_t i = 0; i < v.slope_shape.size(); ++i) {
        if (v.slope_shape[i] >= v.shape_y.size()) {
            fail(name, ": slope shape entry ", i, " is ", v.slope_shape[i], ", expected 0..", v.shape_y.size() - 1);
        }
    }
    for (std::size_t i = 0; i < v.slope_colour_index.size(); ++i) {
        if (v.slope_colour_index[i] < 0 || v.slope_colour_index[i] >= 17) {
            fail(name, ": slope colour index ", static_cast<int>(i) - 40, " is ", v.slope_colour_index[i],
                 ", expected 0..16");
        }
    }
}

ViewTables read_view_tables(std::span<const std::uint8_t> exe, const std::string& name) {
    const auto at = [](std::size_t ds) { return kDsToFile + ds; };
    ViewTables v;
    for (std::size_t i = 0; i < v.track_kind.size(); ++i) {
        v.track_kind[i] = static_cast<std::int8_t>(exe[at(kTrackKind + i)]);
    }
    for (std::size_t i = 0; i < v.kind_continues.size(); ++i) {
        v.kind_continues[i] = exe[at(kKindContinues + i - 128)];
    }
    read_words(exe, at(kTerrainIds), v.terrain_ids);
    read_words(exe, at(kWaterRows), v.water_rows);
    for (std::size_t k = 0; k < v.towers.size(); ++k) {
        const std::size_t base = at(kTowers + 9 * k);
        v.towers[k].variant = exe[base];
        for (std::size_t i = 0; i < kTowerStoreys; ++i) {
            v.towers[k].storey[i] = exe[base + 1 + i];
        }
    }
    read_words(exe, at(kRoofGrowing), v.roof_growing);
    read_words(exe, at(kRoofDone), v.roof_done);
    read_words(exe, at(kSlopeShape), v.slope_shape);
    read_words(exe, at(kShapeY), v.shape_y);
    read_words(exe, at(kShapeHeight), v.shape_height);
    read_words(exe, at(kWallLeft), v.wall_left);
    read_words(exe, at(kWallRight), v.wall_right);
    read_words(exe, at(kWallBottom), v.wall_bottom);
    read_words(exe, at(kSlopeColours), v.slope_colours);
    read_words(exe, at(kSlopeColourIndex - 2 * 40), v.slope_colour_index);
    const auto copy_bytes = [&](std::size_t ds, auto& out) {
        std::copy_n(exe.begin() + static_cast<std::ptrdiff_t>(at(ds)), out.size(), out.begin());
    };
    copy_bytes(kCarColour, v.car_colour);
    copy_bytes(kRecolourLow, v.recolour_low);
    copy_bytes(kRecolourHigh, v.recolour_high);
    v.season_shift = le16(exe, at(kSeasonShift));
    read_words(exe, at(kHalfShapeY), v.half_shape_y);
    copy_bytes(kRotateRemap, v.rotate_remap);
    check_view_tables(v, name);
    return v;
}

SatelliteTables read_satellite_tables(std::span<const std::uint8_t> exe, const std::string& name) {
    const auto at = [](std::size_t ds) { return kDsToFile + ds; };
    SatelliteTables s;
    std::copy_n(exe.begin() + static_cast<std::ptrdiff_t>(at(kSatColour)), s.colour.size(), s.colour.begin());
    for (std::size_t i = 0; i < 3; ++i) {
        s.panel_width[i] = exe[at(kSatWidth + 1 + i)];
        s.thumb_step[i] = exe[at(kSatStep + 1 + i)];
        s.thumb_left[i] = exe[at(kSatLeft + 1 + i)];
        s.thumb_right[i] = exe[at(kSatRight + 1 + i)];
        // The scroll offset is computed as 2 e / k; the panel must hold its frame and map box.
        if (s.thumb_step[i] == 0 || s.panel_width[i] < 48) {
            fail(name, ": satellite stage ", i + 1, " has panel width ", static_cast<int>(s.panel_width[i]),
                 " and thumb step ", static_cast<int>(s.thumb_step[i]), " (expected a width >= 48, a step > 0)");
        }
    }
    return s;
}

// Transport tables (transport.md 2.3, 3.2-3.4, 3.8.4, 4.4, 4.6, 5.1; city-and-market.md 1.9). Keep in sync with
// oa4::sim::transport::kDsRanges, which documents what each range holds.
struct WindowRange {
    std::size_t begin;
    std::size_t end;
};
constexpr std::array<WindowRange, 6> kTransportWindows{{
    {0x0070, 0x0310},  // model tables, slot flags, direction steps, name template pointers
    {0x0F02, 0x0FA6},  // tool price words (station / bus-stop prices, 3.8.4)
    {0x1C32, 0x1E32},  // land class and track kind per sprite
    {0x3800, 0x3BD0},  // block weights, demand profiles, route tables, car sprite tables
    {0x3DC4, 0x3E00},  // price-word count per tool
    {0x47C0, 0x4C10},  // station geometry/templates/stages, distance factors, slope signs, drag pieces, direction sets
}};
constexpr std::size_t kNameTemplatePtr = 0x0306;     // far pointer (offset, image paragraph): trains
constexpr std::size_t kStationTemplatePtr = 0x02FE;  // stations (transport.md 3.8.4a)
constexpr std::size_t kStopTemplatePtr = 0x0302;     // bus stops
constexpr std::size_t kImageToFile = 0x5E00;

// Text at the far pointer stored at DGROUP offset `ptr`; empty (with a warning) if it does not look like a name.
std::string far_text(std::span<const std::uint8_t> exe, std::size_t ptr) {
    const std::size_t off = le16(exe, kDsToFile + ptr);
    const std::size_t seg = le16(exe, kDsToFile + ptr + 2);
    const std::size_t file = seg * 16 + off + kImageToFile;
    std::string text;
    for (std::size_t i = file; i < exe.size() && i < file + 17 && exe[i] != 0; ++i) {
        text.push_back(static_cast<char>(exe[i]));
    }
    const bool printable = text.size() >= 8 && std::ranges::all_of(text, [](char c) { return c >= 0x20 && c < 0x7F; });
    if (!printable) {
        OA4_LOG_WARN("world", "name template at the far pointer DS:{:#06x} ({:04X}:{:04X}) is not text; ignored", ptr,
                     seg, off);
        return {};
    }
    return text;
}

TransportTables read_transport_tables(std::span<const std::uint8_t> exe) {
    const auto at = [](std::size_t ds) { return kDsToFile + ds; };
    TransportTables t;
    for (const WindowRange& r : kTransportWindows) {
        DgroupWindow w;
        w.ds = static_cast<std::uint16_t>(r.begin);
        w.bytes.assign(exe.begin() + static_cast<std::ptrdiff_t>(at(r.begin)),
                       exe.begin() + static_cast<std::ptrdiff_t>(at(r.end)));
        t.windows.push_back(std::move(w));
    }
    t.train_name_template = far_text(exe, kNameTemplatePtr);
    t.station_name_template = far_text(exe, kStationTemplatePtr);
    t.stop_name_template = far_text(exe, kStopTemplatePtr);
    return t;
}

// City and market tables (city-and-market.md 1.4, 1.5, 1.9, 3.2-3.4, 4.1, 6.1). Keep in sync with
// oa4::sim::city::kCityDsRanges, which documents what each range holds.
constexpr std::array<WindowRange, 13> kCityWindows{{
    {0x01FE, 0x0290},  // tower records
    {0x0F02, 0x0FA6},  // building price words
    {0x0FDE, 0x1000},  // storeys words of the building tools
    {0x1630, 0x1646},  // turnover weight per category
    {0x1AC2, 0x1B0A},  // shares outstanding
    {0x1C32, 0x1E32},  // sprite kind, track kind
    {0x355C, 0x372C},  // building pieces, footprints
    {0x385C, 0x395C},  // block weights
    {0x3990, 0x39D8},  // growth types and probabilities
    {0x3B8E, 0x3DC4},  // building tool cursor sizes, water project templates, building materials
    {0x3E02, 0x3E2C},  // category value / margin percent
    {0x3E2C, 0x3E78},  // shore sprites, ski slope and tower directions
    {0x5420, 0x57C8},  // news tables
}};

// Office tool storey-row pictures (ui.md 2.10): built-in cell bytes (15 entries of 9 bytes from 0x0215, the last
// one reads two bytes), row boxes and shifts.
constexpr std::array<WindowRange, 2> kPictureWindows{{
    {0x0215, 0x0215 + 9 * 15},
    {0x3E78, 0x3EDC},
}};

// Message texts the code hands to show_message (texts.md "Strings inside _.EXE").
constexpr std::array<WindowRange, 3> kTextWindows{{
    {0x3222, 0x3280},  // Christmas and New Year greetings (DS:0x3222, DS:0x3259)
    {0x52C8, 0x5330},  // intro picture name and the secretary's greeting after the first new game
    {0x5808, 0x5C98},  // stock-market, loan and bank messages (the last one, DS:0x5C69, ends at 0x5C96)
}};

std::vector<DgroupWindow> read_windows(std::span<const std::uint8_t> exe, std::span<const WindowRange> ranges) {
    std::vector<DgroupWindow> out;
    for (const WindowRange& r : ranges) {
        DgroupWindow w;
        w.ds = static_cast<std::uint16_t>(r.begin);
        w.bytes.assign(exe.begin() + static_cast<std::ptrdiff_t>(kDsToFile + r.begin),
                       exe.begin() + static_cast<std::ptrdiff_t>(kDsToFile + r.end));
        out.push_back(std::move(w));
    }
    return out;
}

int nibble_size(unsigned v) noexcept {
    return v == 15 ? 16 : static_cast<int>(v);
}

}  // namespace

GameTables read_exe_tables(std::span<const std::uint8_t> exe, const std::string& name) {
    OA4_LOG_SCOPE("read_exe_tables", "file={} size={}", name, exe.size());
    if (exe.size() < 2 || exe[0] != 'M' || exe[1] != 'Z') {
        fail(name, ": not a DOS executable (no MZ signature)");
    }
    const std::string hash = sha256_hex(exe);
    if (exe.size() != kExeSize || hash != kExeSha256) {
        fail(name, ": unknown _.EXE build (size ", exe.size(), ", SHA-256 ", hash,
             "); the map tables are only known for the ", "unpatched German CD build (size ", kExeSize, ", SHA-256 ",
             kExeSha256, ")");
    }
    const auto at = [&](std::size_t ds) { return kDsToFile + ds; };

    GameTables t;
    for (std::size_t k = 0; k < kBuildingIdCount; ++k) {
        t.modes[k] = le16(exe, at(kModeBase + 2 * (kBuildingFirstId + k)));
        t.footprints[k] = exe[at(kFootprints + k)];
    }
    std::size_t words = 0;
    for (const std::uint8_t f : t.footprints) {
        words += static_cast<std::size_t>(nibble_size(f & 15U) * nibble_size(f >> 4U));
    }
    if (kPieces + 2 * words > kPiecesEnd) {
        fail(name, ": footprint table needs ", words, " piece words but only ", (kPiecesEnd - kPieces) / 2,
             " fit before the footprint table");
    }
    t.pieces.resize(words);
    for (std::size_t i = 0; i < words; ++i) {
        t.pieces[i] = le16(exe, at(kPieces + 2 * i));
    }
    t.view = read_view_tables(exe, name);
    t.satellite = read_satellite_tables(exe, name);
    t.transport = read_transport_tables(exe);
    t.city_windows = read_windows(exe, kCityWindows);
    t.picture_windows = read_windows(exe, kPictureWindows);
    t.text_windows = read_windows(exe, kTextWindows);
    return t;
}

std::optional<std::uint8_t> dgroup_u8(std::span<const DgroupWindow> windows, std::uint32_t ds) noexcept {
    for (const DgroupWindow& w : windows) {
        if (ds >= w.ds && ds - w.ds < w.bytes.size()) {
            return w.bytes[ds - w.ds];
        }
    }
    return std::nullopt;
}

std::optional<std::int16_t> dgroup_i16(std::span<const DgroupWindow> windows, std::uint32_t ds) noexcept {
    const auto lo = dgroup_u8(windows, ds);
    const auto hi = dgroup_u8(windows, ds + 1);
    if (!lo || !hi) {
        return std::nullopt;
    }
    return static_cast<std::int16_t>(static_cast<std::uint16_t>(*lo | (*hi << 8U)));
}

std::optional<std::string> dgroup_text(std::span<const DgroupWindow> windows, std::uint32_t ds) {
    constexpr std::size_t kMaxText = 256;
    for (const DgroupWindow& w : windows) {
        if (ds < w.ds || ds - w.ds >= w.bytes.size()) {
            continue;
        }
        std::string text;
        for (std::size_t i = ds - w.ds; i < w.bytes.size() && text.size() < kMaxText; ++i) {
            if (w.bytes[i] == 0) {
                return text;
            }
            text.push_back(static_cast<char>(w.bytes[i]));
        }
        return std::nullopt;
    }
    return std::nullopt;
}

bool is_supported_exe(std::span<const std::uint8_t> exe) {
    return exe.size() == kExeSize && sha256_hex(exe) == kExeSha256;
}

GameTables read_exe_tables(const formats::ByteSource& exe) {
    return read_exe_tables(exe.read_vector(0, static_cast<std::size_t>(exe.size())), exe.name());
}

}  // namespace oa4::world
