#include "oa4/sim/transport/map_layers.hpp"

#include <algorithm>

#include "oa4/core/log.hpp"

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
        !check_size("DB", db_file.size(), db.size()) || !check_size("DR", dr_file.size(), dr.size()) ||
        !check_size("DC", dc_file.size(), 2 * dc.size())) {
        return false;
    }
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
    for (int y = 0; y < kMapSize; ++y) {
        for (int x = 0; x < kMapSize; ++x) {
            ++dc[cell_type(x, y)];
            ++dc[kCellTypes + track_entry(x, y)];
        }
    }
}

std::uint16_t MapLayers::cell_type(int x, int y) const {
    const std::size_t i = index(x, y);
    return static_cast<std::uint16_t>(mb[i] + (((mr[i] >> 12U) & 3U) << 8U));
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
    if (type >= kCellTypes) {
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
    if (t >= kCellTypes) {
        OA4_LOG_ERROR("transport", "set_cell_sprite: cell ({}, {}) has type {} outside the catalogue", x, y, t);
        return false;
    }
    // 1f6e:00aa (city-and-market.md 1.12): the type's 16 sprites with `level` replaced, looked up among entry 0 and
    // the used entries - also when nothing changes, so an equal lower entry takes the cell over.
    constexpr auto kWidth = static_cast<std::size_t>(kDbLevels);
    std::array<std::uint8_t, kWidth> list{};
    std::copy_n(db.begin() + static_cast<std::ptrdiff_t>(t * kWidth), kWidth, list.begin());
    list[static_cast<std::size_t>(level)] = sprite;
    const auto row = [&](std::size_t e) { return db.begin() + static_cast<std::ptrdiff_t>(e * kWidth); };
    std::size_t k = kCellTypes;
    for (std::size_t e = 0; e < kCellTypes; ++e) {
        if ((e == 0 || dc[e] != 0) && std::equal(list.begin(), list.end(), row(e))) {
            k = e;
            break;
        }
    }
    if (k == t) {
        return true;
    }
    bool fresh = false;
    if (k == kCellTypes) {
        for (std::size_t e = 1; e < kCellTypes; ++e) {
            if (dc[e] == 0) {
                k = e;
                fresh = true;
                break;
            }
        }
    }
    if (k == kCellTypes) {
        OA4_LOG_ERROR("transport", "set_cell_sprite: cell catalogue full, cell ({}, {}) level {} keeps type {}", x, y,
                      level, t);
        return false;
    }
    // Release t (chosen before, so a new entry is never t itself): below 1 its first 12 sprites become 0xFF, the last
    // 4 keep their values (quirk).
    dc[t] = static_cast<std::uint16_t>(dc[t] - 1U);
    if (static_cast<std::int16_t>(dc[t]) < 1) {
        std::fill_n(row(t), 12, std::uint8_t{0xFF});
        dc[t] = 0;
    }
    if (fresh) {
        std::copy(list.begin(), list.end(), row(k));
        dc[k] = 1;
    } else {
        ++dc[k];
    }
    const std::size_t i = index(x, y);
    mb[i] = static_cast<std::uint8_t>(k & 0xFFU);
    mr[i] = static_cast<std::uint16_t>((mr[i] & ~0x3000U) | (((k >> 8U) & 3U) << 12U));
    OA4_LOG_TRACE("transport", "set_cell_sprite ({}, {}) L{} = {:#04x}: type {} -> {}", x, y, level, sprite, t, k);
    return true;
}

unsigned MapLayers::used_cell_types() const {
    unsigned used = 0;
    for (std::size_t e = 1; e < kCellTypes; ++e) {
        used += dc[e] != 0 ? 1U : 0U;
    }
    return used;
}

}  // namespace oa4::sim::transport
