#include "oa4/save/catalogue_ext.hpp"

#include <algorithm>
#include <format>
#include <fstream>
#include <iterator>
#include <system_error>

#include "oa4/core/log.hpp"

namespace oa4::save {
namespace {

namespace tr = sim::transport;

constexpr std::size_t kDbBytes = tr::kCellTypes * tr::kDbLevels;  // DB.DAT

std::vector<std::uint8_t> u16_le(const std::vector<std::uint16_t>& words) {
    std::vector<std::uint8_t> out(words.size() * 2);
    for (std::size_t i = 0; i < words.size(); ++i) {
        out[2 * i] = static_cast<std::uint8_t>(words[i] & 0xFFU);
        out[2 * i + 1] = static_cast<std::uint8_t>(words[i] >> 8U);
    }
    return out;
}

std::string hex(std::span<const std::uint8_t> bytes) {
    static constexpr std::string_view kDigits = "0123456789ABCDEF";
    std::string out;
    out.reserve(bytes.size() * 2);
    for (const std::uint8_t b : bytes) {
        out += kDigits[b >> 4U];
        out += kDigits[b & 15U];
    }
    return out;
}

int hex_digit(char ch) noexcept {
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'a' && ch <= 'f') {
        return ch - 'a' + 10;
    }
    if (ch >= 'A' && ch <= 'F') {
        return ch - 'A' + 10;
    }
    return -1;
}

// `text` must be exactly 2 x out.size() hex digits.
bool unhex(std::string_view text, std::span<std::uint8_t> out) {
    if (text.size() != 2 * out.size()) {
        return false;
    }
    for (std::size_t i = 0; i < out.size(); ++i) {
        const int hi = hex_digit(text[2 * i]);
        const int lo = hex_digit(text[2 * i + 1]);
        if (hi < 0 || lo < 0) {
            return false;
        }
        out[i] = static_cast<std::uint8_t>(hi * 16 + lo);
    }
    return true;
}

std::optional<CatalogueExtensionInfo> info_of(const Json& ext) {
    if (!ext.is_object()) {
        return std::nullopt;
    }
    CatalogueExtensionInfo info;
    if (const Json* r = ext.find("rows")) {
        info.rows = static_cast<std::size_t>(std::clamp<std::int64_t>(r->as_int(0), 0, 1'000'000));
    }
    if (const Json* s = ext.find("scenario")) {
        info.scenario = static_cast<unsigned>(std::clamp<std::int64_t>(s->as_int(0), 0, 0xFFFF));
    }
    return info;
}

}  // namespace

std::optional<CatalogueExtensionInfo> catalogue_extension(const SaveSet& set) {
    if (!set.has_sidecar()) {
        return std::nullopt;
    }
    const Json* ext = set.sidecar_opt()->unknown.find(kCatalogueKey);
    return ext != nullptr ? info_of(*ext) : std::nullopt;
}

std::optional<CatalogueExtensionInfo> catalogue_extension(const std::filesystem::path& folder) {
    std::ifstream in(folder / std::string(kSidecarFileName), std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    std::error_code ec;
    if (const auto size = std::filesystem::file_size(folder / std::string(kSidecarFileName), ec);
        ec || size > kMaxSidecarBytes) {
        return std::nullopt;
    }
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    try {
        const Sidecar sc = Sidecar::from_json_text(text);
        const Json* ext = sc.unknown.find(kCatalogueKey);
        return ext != nullptr ? info_of(*ext) : std::nullopt;
    } catch (const std::exception& e) {
        OA4_LOG_DEBUG("save", "{}: OPENA4.JSON not readable for the catalogue check: {}", folder.string(), e.what());
        return std::nullopt;
    }
}

Json catalogue_to_json(const tr::MapLayers& map) {
    Json ext = Json::object();
    ext.set("format", Json::number(kCatalogueFormat));
    ext.set("rows", Json::number(static_cast<std::int64_t>(map.cell_types())));
    Json rows = Json::array();
    for (std::size_t t = tr::kCellTypes; t < map.cell_types(); ++t) {
        rows.push_back(Json::string(hex(std::span(map.db).subspan(t * tr::kDbLevels, tr::kDbLevels))));
    }
    ext.set("db", std::move(rows));
    Json lines = Json::array();
    for (int y = 0; y < tr::kMapSize; ++y) {
        lines.push_back(Json::string(hex(std::span(map.mx).subspan(tr::MapLayers::index(0, y), tr::kMapSize))));
    }
    ext.set("mx", std::move(lines));
    return ext;
}

bool store_map_layers(const tr::MapLayers& in, SaveSet& set) {
    std::optional<tr::MapLayers> copy;
    const tr::MapLayers* map = &in;
    if (in.extended()) {
        copy.emplace(in);
        copy->trim_rows();
        copy->compact_catalogue();  // back to the original's format whenever 511 rows suffice
        map = &*copy;
    }
    set.file(SaveFile::mb) = map->mb;
    set.file(SaveFile::mr) = u16_le(map->mr);
    set.file(SaveFile::mh) = map->mh;
    set.file(SaveFile::ma) = map->ma;
    set.file(SaveFile::db).assign(map->db.begin(), map->db.begin() + static_cast<std::ptrdiff_t>(kDbBytes));
    set.file(SaveFile::dr) = map->dr;
    if (map->extended()) {
        // The counts of an extended map are derived (E7 does not apply): DC.DAT gets the recount.
        tr::MapLayers counted = *map;
        counted.recount();
        set.file(SaveFile::dc) = u16_le(counted.dc);
        Sidecar& sc = set.sidecar();
        Json ext = catalogue_to_json(counted);
        if (const Json* old = sc.unknown.find(kCatalogueKey); old != nullptr && old->is_object()) {
            if (const Json* s = old->find("scenario")) {
                ext.set("scenario", *s);  // until SaveSet::write records the current one
            }
        }
        sc.unknown.set(std::string{kCatalogueKey}, std::move(ext));
        sc.remake_only = true;
        sc.vanilla = false;
        OA4_LOG_DEBUG("save", "catalogue extension: {} DB rows, {} stacks in use", counted.cell_types(),
                      counted.used_cell_types());
        return true;
    }
    set.file(SaveFile::dc) = u16_le(map->dc);
    if (set.has_sidecar() && set.sidecar().unknown.erase(kCatalogueKey)) {
        Sidecar& sc = set.sidecar();
        sc.remake_only = std::ranges::any_of(sc.mods, &SidecarMod::remake_only);
        OA4_LOG_INFO("save", "the catalogue fits the original's 511 stacks again: extension removed");
    }
    return false;
}

std::string unlimited_refusal(std::string_view what, const CatalogueExtensionInfo& info) {
    return std::format(
        "{} uses the remake-only unlimited cell catalogue ({} DB rows; the original holds 512 incl. the void row). "
        "Switch on the rule option tweak.unlimited_catalogue (Extras > Tweaks: Unlimited catalogue) to load it; the "
        "original game lists it as an empty slot",
        what, info.rows);
}

std::optional<std::string> load_map_layers(const SaveSet& set, tr::MapLayers& map, bool allow_unlimited) {
    if (!map.load_raw(set.file(SaveFile::mb), set.file(SaveFile::mr), set.file(SaveFile::mh), set.file(SaveFile::ma),
                      set.file(SaveFile::db), set.file(SaveFile::dr), set.file(SaveFile::dc))) {
        return std::string{"the map layers have the wrong size (see the log)"};
    }
    if (!set.has_sidecar()) {
        return std::nullopt;
    }
    const Json* ext = set.sidecar_opt()->unknown.find(kCatalogueKey);
    if (ext == nullptr) {
        return std::nullopt;
    }
    const auto info = info_of(*ext);
    if (!info) {
        return std::string{"OPENA4.JSON: \"catalogue\" is not an object"};
    }
    const std::int64_t format = ext->find("format") != nullptr ? ext->find("format")->as_int(0) : 0;
    if (format > kCatalogueFormat) {
        return std::format(
            "OPENA4.JSON: the catalogue extension has format {} (this release reads {}); it was written by a newer "
            "release",
            format, kCatalogueFormat);
    }
    if (format < 1) {
        return std::format("OPENA4.JSON: the catalogue extension has no valid format number ({})", format);
    }
    if (!allow_unlimited) {
        return unlimited_refusal("the map", *info);
    }
    if (info->rows <= tr::kCellTypes || info->rows > tr::kMaxCellTypes) {
        return std::format("OPENA4.JSON: catalogue rows {} outside {}..{}", info->rows, tr::kCellTypes + 1,
                           tr::kMaxCellTypes);
    }
    const Json* rows = ext->find("db");
    const Json* lines = ext->find("mx");
    if (rows == nullptr || !rows->is_array() || rows->items().size() != info->rows - tr::kCellTypes) {
        return std::format("OPENA4.JSON: catalogue \"db\" must list the {} rows 512..{}", info->rows - tr::kCellTypes,
                           info->rows - 1);
    }
    if (lines == nullptr || !lines->is_array() || lines->items().size() != static_cast<std::size_t>(tr::kMapSize)) {
        return std::format("OPENA4.JSON: catalogue \"mx\" must have {} lines", tr::kMapSize);
    }
    std::vector<std::uint8_t> db(info->rows * tr::kDbLevels, tr::kNoSprite);
    std::copy(map.db.begin(), map.db.end(), db.begin());
    for (std::size_t r = 0; r < rows->items().size(); ++r) {
        auto row = std::span(db).subspan((tr::kCellTypes + r) * tr::kDbLevels, tr::kDbLevels);
        if (!unhex(rows->items()[r].as_string(), row)) {
            return std::format("OPENA4.JSON: catalogue row {} is not {} hex digits", tr::kCellTypes + r,
                               2 * tr::kDbLevels);
        }
    }
    std::vector<std::uint8_t> mx(tr::kMapCells, 0);
    for (int y = 0; y < tr::kMapSize; ++y) {
        auto line = std::span(mx).subspan(tr::MapLayers::index(0, y), tr::kMapSize);
        if (!unhex(lines->items()[static_cast<std::size_t>(y)].as_string(), line)) {
            return std::format("OPENA4.JSON: catalogue \"mx\" line {} is not {} hex digits", y, 2 * tr::kMapSize);
        }
    }
    for (int y = 0; y < tr::kMapSize; ++y) {
        for (int x = 0; x < tr::kMapSize; ++x) {
            const std::size_t i = tr::MapLayers::index(x, y);
            if ((map.mr[i] & 0x2000U) != 0) {
                return std::format("cell ({}, {}): MR bit 13 is set in a map with the catalogue extension", x, y);
            }
            const std::size_t type = map.mb[i] + (static_cast<std::size_t>((map.mr[i] >> 12U) & 1U) << 8U) +
                                     (static_cast<std::size_t>(mx[i]) << 9U);
            if (type >= info->rows) {
                return std::format("cell ({}, {}): cell type {} outside the {} catalogue rows", x, y, type, info->rows);
            }
        }
    }
    map.db = std::move(db);
    map.mx = std::move(mx);
    map.unlimited_catalogue = true;
    map.recount();  // the counts of an extended map are derived
    map.trim_rows();
    OA4_LOG_INFO("save", "unlimited catalogue: {} DB rows, {} stacks in use", map.cell_types(), map.used_cell_types());
    return std::nullopt;
}

}  // namespace oa4::save
