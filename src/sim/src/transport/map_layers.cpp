#include "oa4/sim/transport/map_layers.hpp"

#include <algorithm>

#include "oa4/core/log.hpp"
#include "oa4/core/piece_layer.hpp"

namespace oa4::sim::transport {
namespace {

bool check_size(const char* name, std::size_t actual, std::size_t expected) {
    if (actual != expected) {
        OA4_LOG_ERROR("transport", "MapLayers: {} has {} bytes, expected {}", name, actual, expected);
        return false;
    }
    return true;
}

std::array<int, 4> corner_values(const MapLayers& m, int x, int y) {
    const auto h = [&](int cx, int cy) {
        return m.height_raw(std::clamp(cx, 0, kMapSize - 1), std::clamp(cy, 0, kMapSize - 1)) & 0x3F;
    };
    const int xs = x + (y & 1);
    return {h(xs, y - 1), h(x, y), h(x + 1, y), h(xs, y + 1)};
}

}  // namespace

bool MapLayers::load_raw(std::span<const std::uint8_t> mb_file, std::span<const std::uint8_t> mr_file,
                         std::span<const std::uint8_t> mh_file, std::span<const std::uint8_t> ma_file,
                         std::span<const std::uint8_t> db_file, std::span<const std::uint8_t> dr_file,
                         std::span<const std::uint8_t> dc_file) {
    if (!check_size("MB", mb_file.size(), kMapCells) || !check_size("MR", mr_file.size(), 2 * kMapCells) ||
        !check_size("MH", mh_file.size(), kMapCells) || !check_size("MA", ma_file.size(), kMapCells) ||
        !check_size("DB", db_file.size(), kCellTypes * kDbLevels) || !check_size("DR", dr_file.size(), dr.size()) ||
        !check_size("DC", dc_file.size(), 2 * dc.size())) {
        return false;
    }
    reset_extension();
    pieces.clear();
    mb.assign(mb_file.begin(), mb_file.end());
    mh.assign(mh_file.begin(), mh_file.end());
    ma.assign(ma_file.begin(), ma_file.end());
    db.assign(db_file.begin(), db_file.end());
    dr.assign(dr_file.begin(), dr_file.end());
    for (std::size_t i = 0; i < kMapCells; ++i) {
        mr[i] = static_cast<std::uint16_t>(mr_file[2 * i] | (mr_file[2 * i + 1] << 8U));
    }
    for (std::size_t i = 0; i < dc.size(); ++i) {
        dc[i] = static_cast<std::uint16_t>(dc_file[2 * i] | (dc_file[2 * i + 1] << 8U));
    }
    return true;
}

void MapLayers::recount() {
    std::ranges::fill(dc, std::uint16_t{0});
    dcx.assign(cell_types() > kCellTypes ? cell_types() - kCellTypes : 0, 0);
    for (int y = 0; y < kMapSize; ++y) {
        for (int x = 0; x < kMapSize; ++x) {
            const std::size_t t = cell_type(x, y);
            if (t < kCellTypes) {
                ++dc[t];
            } else if (t - kCellTypes < dcx.size()) {
                ++dcx[t - kCellTypes];
            } else {
                // MR bit 13 without rows behind it (corrupt data): counted where the original's index lands, in DC.
                ++dc[t % dc.size()];
            }
            ++dc[kCellTypes + track_entry(x, y)];
        }
    }
}

std::uint16_t MapLayers::cell_type(int x, int y) const {
    const std::size_t i = index(x, y);
    return static_cast<std::uint16_t>(mb[i] + (((mr[i] >> 12U) & 3U) << 8U) + (static_cast<unsigned>(mx[i]) << 9U));
}

std::uint16_t MapLayers::type_count(std::size_t type) const {
    if (type < kCellTypes) {
        return dc[type];
    }
    return type - kCellTypes < dcx.size() ? dcx[type - kCellTypes] : std::uint16_t{0};
}

void MapLayers::store_cell_type(int x, int y, std::size_t type) {
    const std::size_t i = index(x, y);
    mb[i] = static_cast<std::uint8_t>(type & 0xFFU);
    mr[i] = static_cast<std::uint16_t>((mr[i] & ~0x3000U) | (((type >> 8U) & 1U) << 12U));
    mx[i] = static_cast<std::uint8_t>(type >> 9U);
}

void MapLayers::reset_extension() {
    std::ranges::fill(mx, std::uint8_t{0});
    dcx.clear();
    db.resize(kCellTypes * kDbLevels, kNoSprite);
}

bool MapLayers::compact_catalogue() {
    if (!extended()) {
        return true;
    }
    std::vector<std::size_t> target(cell_types(), 0);  // new row of each used row >= 512
    std::size_t free_row = 1;
    for (std::size_t t = kCellTypes; t < cell_types(); ++t) {
        if (type_count(t) == 0) {
            continue;
        }
        while (free_row < kCellTypes && dc[free_row] != 0) {
            ++free_row;
        }
        if (free_row == kCellTypes) {
            OA4_LOG_DEBUG("transport", "compact_catalogue: {} stacks in use, more than the {} rows of DB.DAT",
                          used_cell_types(), kCellTypes - 1);
            return false;
        }
        target[t] = free_row++;
    }
    for (std::size_t t = kCellTypes; t < cell_types(); ++t) {
        if (const std::size_t k = target[t]; k != 0) {
            std::copy_n(db.begin() + static_cast<std::ptrdiff_t>(t * kDbLevels), kDbLevels,
                        db.begin() + static_cast<std::ptrdiff_t>(k * kDbLevels));
            dc[k] = dcx[t - kCellTypes];
        }
    }
    for (int y = 0; y < kMapSize; ++y) {
        for (int x = 0; x < kMapSize; ++x) {
            if (const std::size_t t = cell_type(x, y); t >= kCellTypes) {
                store_cell_type(x, y, target[t]);
            }
        }
    }
    const std::size_t rows = cell_types();
    reset_extension();
    OA4_LOG_DEBUG("transport", "compact_catalogue: {} DB rows -> 512, {} stacks in use", rows, used_cell_types());
    return true;
}

namespace {
constexpr std::array<std::uint8_t, 4> kExtMagic{'O', 'A', '4', 'X'};
}  // namespace

std::vector<std::uint8_t> MapLayers::extension_bytes() const {
    if (!extended()) {
        return {};
    }
    const std::size_t rows = cell_types();
    std::vector<std::uint8_t> out(kExtMagic.begin(), kExtMagic.end());
    for (unsigned k = 0; k < 4; ++k) {
        out.push_back(static_cast<std::uint8_t>(rows >> (8U * k)));
    }
    out.insert(out.end(), mx.begin(), mx.end());
    out.insert(out.end(), db.begin() + static_cast<std::ptrdiff_t>(kCellTypes * kDbLevels), db.end());
    for (std::size_t t = kCellTypes; t < rows; ++t) {
        const std::uint16_t n = type_count(t);
        out.push_back(static_cast<std::uint8_t>(n & 0xFFU));
        out.push_back(static_cast<std::uint8_t>(n >> 8U));
    }
    return out;
}

bool MapLayers::load_extension(std::span<const std::uint8_t> blob) {
    if (blob.empty()) {
        reset_extension();
        return true;
    }
    if (blob.size() < 8 + kMapCells || !std::equal(kExtMagic.begin(), kExtMagic.end(), blob.begin())) {
        OA4_LOG_ERROR("transport", "load_extension: {} bytes without the OA4X header", blob.size());
        return false;
    }
    std::size_t rows = 0;
    for (unsigned k = 0; k < 4; ++k) {
        rows |= static_cast<std::size_t>(blob[4 + k]) << (8U * k);
    }
    const std::size_t extra = rows > kCellTypes ? rows - kCellTypes : 0;
    if (rows > kMaxCellTypes || blob.size() != 8 + kMapCells + extra * (kDbLevels + 2)) {
        OA4_LOG_ERROR("transport", "load_extension: {} rows do not fit {} bytes", rows, blob.size());
        return false;
    }
    const auto* p = blob.data() + 8;
    std::copy_n(p, kMapCells, mx.begin());
    p += kMapCells;
    db.resize(kCellTypes * kDbLevels);
    db.insert(db.end(), p, p + extra * kDbLevels);
    p += extra * kDbLevels;
    dcx.assign(extra, 0);
    for (std::size_t e = 0; e < extra; ++e) {
        dcx[e] = static_cast<std::uint16_t>(p[2 * e] | (p[2 * e + 1] << 8U));
    }
    return true;
}

std::uint8_t MapLayers::track_sprite(int x, int y, int level) const {
    // 1f6e:0536 checks only the level (transport.md 9): x/y address the MR array linearly, so x = 128 reads the next
    // row's x = 0. Beyond the 16,384 entries the original reads other memory; that reads "no piece" here.
    if (level < 0 || level >= kDrLevels) {
        return kNoSprite;
    }
    const long long linear = static_cast<long long>(y) * kMapSize + x;
    if (linear < 0 || linear >= static_cast<long long>(kMapCells)) {
        return kNoSprite;
    }
    const std::size_t entry = mr[static_cast<std::size_t>(linear)] & 0x3FFU;
    return dr[entry * kDrLevels + static_cast<std::size_t>(level)];
}

std::uint8_t MapLayers::cell_sprite(int x, int y, int level) const {
    if (!inside(x, y) || level < 0 || level >= kDbLevels) {
        return kNoSprite;
    }
    const std::size_t type = cell_type(x, y);
    if (type >= cell_types()) {
        return kNoSprite;
    }
    return db[type * kDbLevels + static_cast<std::size_t>(level)];
}

int MapLayers::ground_level(int x, int y) const {
    const auto c = corner_values(*this, x, y);
    return *std::ranges::min_element(c) / 4;
}

int MapLayers::max_corner(int x, int y) const {
    const auto c = corner_values(*this, x, y);
    return *std::ranges::max_element(c);
}

namespace {

// The catalogue setter of transport.md 3.6a for one catalogue (DR rows of 12 levels / DB rows of 16): the row of the
// cell's entry with `level` replaced is looked up among the used rows (entry 0 always counts), else the lowest free
// entry >= 1 is taken - chosen before the old entry is released. Then the old entry's count drops without a guard; a
// count below 1 fills its row with 0xFE and sets 0 (quirk 17, also entry 0); only then is a new row copied. Returns
// the new entry, or -1 when the catalogue is full (nothing changed).
int catalogue_set(std::vector<std::uint8_t>& rows, std::uint16_t* counts, std::size_t entries, std::size_t width,
                  std::size_t old_entry, int level, std::uint8_t sprite) {
    std::array<std::uint8_t, kDbLevels> list{};
    std::copy_n(rows.begin() + static_cast<std::ptrdiff_t>(old_entry * width), width, list.begin());
    if (list[static_cast<std::size_t>(level)] == sprite) {
        return static_cast<int>(old_entry);
    }
    list[static_cast<std::size_t>(level)] = sprite;
    const auto equals = [&](std::size_t e) {
        return std::equal(list.begin(), list.begin() + static_cast<std::ptrdiff_t>(width),
                          rows.begin() + static_cast<std::ptrdiff_t>(e * width));
    };
    std::size_t found = entries;
    for (std::size_t e = 0; e < entries; ++e) {
        if ((e == 0 || counts[e] != 0) && equals(e)) {
            found = e;
            break;
        }
    }
    bool fresh = false;
    if (found == entries) {
        for (std::size_t e = 1; e < entries; ++e) {
            if (counts[e] == 0) {
                found = e;
                fresh = true;
                break;
            }
        }
    }
    if (found == entries) {
        return -1;
    }
    counts[old_entry] = static_cast<std::uint16_t>(counts[old_entry] - 1U);
    if (static_cast<std::int16_t>(counts[old_entry]) < 1) {
        std::fill_n(rows.begin() + static_cast<std::ptrdiff_t>(old_entry * width), width, std::uint8_t{0xFE});
        counts[old_entry] = 0;
    }
    if (fresh) {
        std::copy_n(list.begin(), width, rows.begin() + static_cast<std::ptrdiff_t>(found * width));
    }
    ++counts[found];
    return static_cast<int>(found);
}

}  // namespace

bool MapLayers::set_track_sprite(int x, int y, int level, std::uint8_t sprite) {
    if (!inside(x, y) || level < 0 || level >= kDrLevels) {
        OA4_LOG_ERROR("transport", "set_track_sprite: cell ({}, {}) level {} outside the map", x, y, level);
        return false;
    }
    const std::size_t old_entry = track_entry(x, y);
    const int entry = catalogue_set(dr, dc.data() + kCellTypes, kTrackEntries, kDrLevels, old_entry, level, sprite);
    if (entry < 0) {
        OA4_LOG_ERROR("transport", "set_track_sprite: track catalogue full, cell ({}, {}) level {} keeps entry {}", x,
                      y, level, old_entry);
        return false;
    }
    std::uint16_t& word = mr[index(x, y)];
    word = static_cast<std::uint16_t>((word & ~0x3FFU) | static_cast<unsigned>(entry));
    OA4_LOG_TRACE("transport", "set_track_sprite ({}, {}) L{} = {:#04x}: entry {} -> {}", x, y, level, sprite,
                  old_entry, entry);
    return true;
}

bool MapLayers::set_cell_sprite(int x, int y, int level, std::uint8_t sprite) {
    if (!inside(x, y) || level < 0 || level >= kDbLevels) {
        OA4_LOG_ERROR("transport", "set_cell_sprite: cell ({}, {}) level {} outside the map", x, y, level);
        return false;
    }
    const std::size_t t = cell_type(x, y);
    const std::size_t rows = cell_types();
    if (t >= rows) {
        OA4_LOG_ERROR("transport", "set_cell_sprite: cell ({}, {}) has type {} outside the catalogue", x, y, t);
        return false;
    }
    // 1f6e:00aa (city-and-market.md 1.12): the type's 16 sprites with `level` replaced, looked up among entry 0 and
    // the used entries - also when nothing changes, so an equal lower entry takes the cell over.
    constexpr auto kWidth = static_cast<std::size_t>(kDbLevels);
    std::array<std::uint8_t, kWidth> list{};
    std::copy_n(db.begin() + static_cast<std::ptrdiff_t>(t * kWidth), kWidth, list.begin());
    const std::uint8_t list_before_level = list[static_cast<std::size_t>(level)];
    list[static_cast<std::size_t>(level)] = sprite;
    const auto row = [&](std::size_t e) { return db.begin() + static_cast<std::ptrdiff_t>(e * kWidth); };
    std::size_t k = rows;
    for (std::size_t e = 0; e < rows; ++e) {
        if ((e == 0 || type_count(e) != 0) && std::equal(list.begin(), list.end(), row(e))) {
            k = e;
            break;
        }
    }
    if (k == t) {
        return true;
    }
    bool fresh = false;
    if (k == rows) {
        for (std::size_t e = 1; e < rows; ++e) {
            if (type_count(e) == 0) {
                k = e;
                fresh = true;
                break;
            }
        }
    }
    if (k == rows && unlimited_catalogue && rows < kMaxCellTypes) {
        // Unlimited catalogue (M9.16): a new row at the end; its count is set below.
        db.resize(db.size() + kWidth, kNoSprite);
        dcx.resize(cell_types() - kCellTypes, 0);
        fresh = true;
    }
    if (k == rows && !fresh) {
        OA4_LOG_ERROR("transport", "set_cell_sprite: cell catalogue full, cell ({}, {}) level {} keeps type {}", x, y,
                      level, t);
        return false;
    }
    std::uint16_t& old_count = t < kCellTypes ? dc[t] : dcx[t - kCellTypes];
    // Release t (chosen before, so a new entry is never t itself): below 1 its first 12 sprites become 0xFF, the last
    // 4 keep their values (quirk).
    old_count = static_cast<std::uint16_t>(old_count - 1U);
    if (static_cast<std::int16_t>(old_count) < 1) {
        std::fill_n(row(t), 12, std::uint8_t{0xFF});
        old_count = 0;
    }
    std::uint16_t& new_count = k < kCellTypes ? dc[k] : dcx[k - kCellTypes];
    if (fresh) {
        std::copy(list.begin(), list.end(), row(k));
        new_count = 1;
    } else {
        ++new_count;
    }
    // Issue #195: the building the entry described no longer stands on this cell.
    if (piece_entry(x, y, level) != 0 && list_before_level != sprite) {
        OA4_LOG_TRACE("transport", "set_cell_sprite ({}, {}) L{}: piece entry {:#06x} dropped", x, y, level,
                      piece_entry(x, y));
        (void)set_piece_entry(x, y, 0);
    }
    store_cell_type(x, y, k);
    trim_rows();
    OA4_LOG_TRACE("transport", "set_cell_sprite ({}, {}) L{} = {:#04x}: type {} -> {}", x, y, level, sprite, t, k);
    return true;
}

void MapLayers::trim_rows() {
    while (cell_types() > kCellTypes && dcx.back() == 0) {
        db.resize(db.size() - kDbLevels);
        dcx.pop_back();
    }
}

unsigned MapLayers::used_cell_types() const {
    unsigned used = 0;
    for (std::size_t e = 1; e < cell_types(); ++e) {
        used += type_count(e) != 0 ? 1U : 0U;
    }
    return used;
}

bool MapLayers::catalogue_nearly_full(int w, int h) const {
    return !unlimited_catalogue && used_cell_types() + static_cast<unsigned>(w * h) > kCellTypes - 1;
}

std::uint16_t MapLayers::piece_entry(int x, int y) const noexcept {
    return pieces.empty() || !inside(x, y) ? std::uint16_t{0} : pieces[index(x, y)];
}

std::uint16_t MapLayers::piece_entry(int x, int y, int level) const noexcept {
    const std::uint16_t e = piece_entry(x, y);
    return e != 0 && core::pieces::level_of(e) == level ? e : std::uint16_t{0};
}

bool MapLayers::set_piece_entry(int x, int y, std::uint16_t entry) {
    if (!inside(x, y)) {
        OA4_LOG_ERROR("transport", "set_piece_entry: cell ({}, {}) outside the map", x, y);
        return false;
    }
    if (pieces.empty()) {
        if (entry == 0) {
            return true;
        }
        pieces.assign(kMapCells, 0);
    }
    pieces[index(x, y)] = entry;
    if (entry == 0 && std::ranges::all_of(pieces, [](std::uint16_t e) { return e == 0; })) {
        pieces.clear();  // the last entry is gone: the map is in the original's format again
    }
    return true;
}

std::vector<std::uint8_t> MapLayers::piece_bytes() const {
    std::vector<std::uint8_t> out;
    out.reserve(2 * pieces.size());
    for (const std::uint16_t e : pieces) {
        out.push_back(static_cast<std::uint8_t>(e & 0xFFU));
        out.push_back(static_cast<std::uint8_t>(e >> 8U));
    }
    return out;
}

bool MapLayers::load_piece_bytes(std::span<const std::uint8_t> blob) {
    pieces.clear();
    if (blob.empty()) {
        return true;
    }
    if (blob.size() != 2 * kMapCells) {
        OA4_LOG_ERROR("transport", "load_piece_bytes: {} bytes, expected {} or none", blob.size(), 2 * kMapCells);
        return false;
    }
    pieces.resize(kMapCells);
    for (std::size_t i = 0; i < kMapCells; ++i) {
        pieces[i] = static_cast<std::uint16_t>(blob[2 * i] | (blob[2 * i + 1] << 8U));
    }
    if (std::ranges::all_of(pieces, [](std::uint16_t e) { return e == 0; })) {
        pieces.clear();
    }
    return true;
}

}  // namespace oa4::sim::transport
