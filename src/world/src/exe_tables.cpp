#include "oa4/world/exe_tables.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <sstream>
#include <string_view>
#include <utility>

#include "oa4/core/log.hpp"
#include "oa4/core/sha256.hpp"
#include "oa4/formats/error.hpp"
#include "oa4/formats/exe_layout.hpp"

namespace oa4::world {
namespace {

using oa4::formats::ExeDgroup;
using oa4::formats::FormatError;

template <class... Parts>
[[noreturn]] void fail(const Parts&... parts) {
    std::ostringstream os;
    (os << ... << parts);
    throw FormatError(os.str());
}

// DGROUP offsets from maps.md. The mode table is indexed by id with base 0x35DC.
constexpr std::size_t kModeBase = 0x35DC;
constexpr std::size_t kFootprints = 0x3714;
constexpr std::size_t kPieces = 0x355C;
constexpr std::size_t kPiecesEnd = kFootprints;  // the piece words end where the footprint bytes begin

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
void read_words(const ExeDgroup& dg, std::size_t ds, std::array<T, N>& out) {
    for (std::size_t i = 0; i < N; ++i) {
        out[i] = static_cast<T>(dg.u16(static_cast<std::uint32_t>(ds + 2 * i)));
    }
}

template <std::size_t N>
void read_bytes(const ExeDgroup& dg, std::size_t ds, std::array<std::uint8_t, N>& out) {
    const std::size_t f = dg.at(static_cast<std::uint32_t>(ds), N);
    std::copy_n(dg.bytes().begin() + static_cast<std::ptrdiff_t>(f), N, out.begin());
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

ViewTables read_view_tables(const ExeDgroup& dg, const std::string& name) {
    const auto u8 = [&](std::size_t ds) { return dg.u8(static_cast<std::uint32_t>(ds)); };
    ViewTables v;
    for (std::size_t i = 0; i < v.track_kind.size(); ++i) {
        v.track_kind[i] = static_cast<std::int8_t>(u8(kTrackKind + i));
    }
    for (std::size_t i = 0; i < v.kind_continues.size(); ++i) {
        v.kind_continues[i] = u8(kKindContinues + i - 128);
    }
    read_words(dg, kTerrainIds, v.terrain_ids);
    read_words(dg, kWaterRows, v.water_rows);
    for (std::size_t k = 0; k < v.towers.size(); ++k) {
        const std::size_t base = kTowers + 9 * k;
        v.towers[k].variant = u8(base);
        for (std::size_t i = 0; i < kTowerStoreys; ++i) {
            v.towers[k].storey[i] = u8(base + 1 + i);
        }
    }
    read_words(dg, kRoofGrowing, v.roof_growing);
    read_words(dg, kRoofDone, v.roof_done);
    read_words(dg, kSlopeShape, v.slope_shape);
    read_words(dg, kShapeY, v.shape_y);
    read_words(dg, kShapeHeight, v.shape_height);
    read_words(dg, kWallLeft, v.wall_left);
    read_words(dg, kWallRight, v.wall_right);
    read_words(dg, kWallBottom, v.wall_bottom);
    read_words(dg, kSlopeColours, v.slope_colours);
    read_words(dg, kSlopeColourIndex - 2 * 40, v.slope_colour_index);
    read_bytes(dg, kCarColour, v.car_colour);
    read_bytes(dg, kRecolourLow, v.recolour_low);
    read_bytes(dg, kRecolourHigh, v.recolour_high);
    v.season_shift = dg.u16(static_cast<std::uint32_t>(kSeasonShift));
    read_words(dg, kHalfShapeY, v.half_shape_y);
    read_bytes(dg, kRotateRemap, v.rotate_remap);
    check_view_tables(v, name);
    return v;
}

SatelliteTables read_satellite_tables(const ExeDgroup& dg, const std::string& name) {
    const auto u8 = [&](std::size_t ds) { return dg.u8(static_cast<std::uint32_t>(ds)); };
    SatelliteTables s;
    read_bytes(dg, kSatColour, s.colour);
    for (std::size_t i = 0; i < 3; ++i) {
        s.panel_width[i] = u8(kSatWidth + 1 + i);
        s.thumb_step[i] = u8(kSatStep + 1 + i);
        s.thumb_left[i] = u8(kSatLeft + 1 + i);
        s.thumb_right[i] = u8(kSatRight + 1 + i);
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
// Text at the far pointer stored at DGROUP offset `ptr`; empty (with a warning) if it does not look like a name.
std::string far_text(const ExeDgroup& dg, std::size_t ptr) {
    const std::span<const std::uint8_t> exe = dg.bytes();
    const std::uint16_t off = dg.u16(static_cast<std::uint32_t>(ptr));
    const std::uint16_t seg = dg.u16(static_cast<std::uint32_t>(ptr + 2));
    const std::size_t file = dg.far(seg, off);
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

DgroupWindow read_window(const ExeDgroup& dg, WindowRange r) {
    DgroupWindow w;
    w.ds = static_cast<std::uint16_t>(r.begin);
    w.bytes.reserve(r.end - r.begin);
    // Byte by byte: a window may span several blocks of a build whose tables lie in another order.
    for (std::size_t ds = r.begin; ds < r.end; ++ds) {
        w.bytes.push_back(dg.u8(static_cast<std::uint32_t>(ds)));
    }
    return w;
}

TransportTables read_transport_tables(const ExeDgroup& dg) {
    TransportTables t;
    for (const WindowRange& r : kTransportWindows) {
        t.windows.push_back(read_window(dg, r));
    }
    t.train_name_template = far_text(dg, kNameTemplatePtr);
    t.station_name_template = far_text(dg, kStationTemplatePtr);
    t.stop_name_template = far_text(dg, kStopTemplatePtr);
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

std::vector<DgroupWindow> read_windows(const ExeDgroup& dg, std::span<const WindowRange> ranges) {
    std::vector<DgroupWindow> out;
    for (const WindowRange& r : ranges) {
        out.push_back(read_window(dg, r));
    }
    return out;
}

// The own texts by their reference offsets. Another build keeps them elsewhere and with other lengths (its
// language), so each text becomes a window of its own at the reference offset: dgroup_text() finds it unchanged.
std::vector<DgroupWindow> read_text_windows(const ExeDgroup& dg) {
    if (dg.layout().is_reference()) {
        return read_windows(dg, kTextWindows);
    }
    constexpr std::size_t kMaxText = 256;
    std::vector<DgroupWindow> out;
    for (const formats::DsMove& m : dg.layout().texts) {
        if (m.here == 0) {
            OA4_LOG_INFO("world", "the {} build has no text for DS:{:#06x}", dg.layout().name, m.reference);
            continue;
        }
        DgroupWindow w;
        w.ds = m.reference;
        for (std::size_t f = dg.own(m.here); f < dg.bytes().size() && w.bytes.size() < kMaxText; ++f) {
            w.bytes.push_back(dg.bytes()[f]);
            if (dg.bytes()[f] == 0) {
                break;
            }
        }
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
    const formats::ExeLayout* layout = formats::find_exe_layout(exe);
    if (layout == nullptr) {
        std::string builds;
        for (const formats::KnownExe& k : formats::known_exes()) {
            builds +=
                std::format("{}{} (size {}, SHA-256 {})", builds.empty() ? "" : ", ", k.edition, k.size, k.sha256);
        }
        fail(name, ": unknown _.EXE build (size ", exe.size(), ", SHA-256 ", sha256_hex(exe),
             "); the tables are known for the unpatched builds ", builds);
    }
    OA4_LOG_DEBUG("world", "{}: {} build", name, layout->name);
    const ExeDgroup dg(exe, *layout);
    const auto ds = [](std::size_t v) { return static_cast<std::uint32_t>(v); };

    GameTables t;
    t.layout_id = std::string{layout->id};
    for (std::size_t k = 0; k < kBuildingIdCount; ++k) {
        t.modes[k] = dg.u16(ds(kModeBase + 2 * (kBuildingFirstId + k)));
        t.footprints[k] = dg.u8(ds(kFootprints + k));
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
        t.pieces[i] = dg.u16(ds(kPieces + 2 * i));
    }
    t.view = read_view_tables(dg, name);
    t.satellite = read_satellite_tables(dg, name);
    t.transport = read_transport_tables(dg);
    t.city_windows = read_windows(dg, kCityWindows);
    t.picture_windows = read_windows(dg, kPictureWindows);
    t.text_windows = read_text_windows(dg);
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
    // A window that starts at `ds` first: the per-text windows of another build may be longer than the reference's
    // text and reach over the next reference offset (read_text_windows).
    const auto starts = std::ranges::find(windows, ds, [](const DgroupWindow& w) { return std::uint32_t{w.ds}; });
    for (const DgroupWindow& w :
         starts != windows.end() ? windows.subspan(static_cast<std::size_t>(starts - windows.begin()), 1) : windows) {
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
    return formats::find_exe_layout(exe) != nullptr;
}

GameTables read_exe_tables(const formats::ByteSource& exe) {
    return read_exe_tables(exe.read_vector(0, static_cast<std::size_t>(exe.size())), exe.name());
}

}  // namespace oa4::world
