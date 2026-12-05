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

bool MapLayers::set_track_sprite(int x, int y, int level, std::uint8_t sprite) {
    if (!inside(x, y) || level < 0 || level >= kDrLevels) {
        OA4_LOG_ERROR("transport", "set_track_sprite: cell ({}, {}) level {} outside the map", x, y, level);
        return false;
    }
    const std::size_t old_entry = track_entry(x, y);
    std::array<std::uint8_t, kDrLevels> list{};
    std::copy_n(dr.begin() + static_cast<std::ptrdiff_t>(old_entry * kDrLevels), kDrLevels, list.begin());
    if (list[static_cast<std::size_t>(level)] == sprite) {
        return true;
    }
    list[static_cast<std::size_t>(level)] = sprite;
    const auto entry_equals = [&](std::size_t e) {
        return std::equal(list.begin(), list.end(), dr.begin() + static_cast<std::ptrdiff_t>(e * kDrLevels));
    };
    // transport.md 3.6a step 2: the lowest matching entry that is entry 0 or in use.
    std::size_t new_entry = kTrackEntries;
    for (std::size_t e = 0; e < kTrackEntries; ++e) {
        if ((e == 0 || dc[kCellTypes + e] != 0) && entry_equals(e)) {
            new_entry = e;
            break;
        }
    }
    // Step 3: else the lowest free entry >= 1, chosen before the old entry is released.
    bool fresh = false;
    if (new_entry == kTrackEntries) {
        for (std::size_t e = 1; e < kTrackEntries; ++e) {
            if (dc[kCellTypes + e] == 0) {
                new_entry = e;
                fresh = true;
                break;
            }
        }
    }
    if (new_entry == kTrackEntries) {
        OA4_LOG_ERROR("transport", "set_track_sprite: track catalogue full, cell ({}, {}) level {} keeps entry {}", x,
                      y, level, old_entry);
        return false;
    }
    // The new row is written before the old one is released: with an in-use entry whose count is 0 (damaged DC) the
    // free entry is the old entry itself and the release then wipes the row (verified: lock-step, Vancouver).
    if (fresh) {
        std::ranges::copy(list, dr.begin() + static_cast<std::ptrdiff_t>(new_entry * kDrLevels));
    }
    // Step 4: a count below 1 (signed) after the decrement frees the row, filled with 0xFE - also entry 0.
    std::uint16_t& old_count = dc[kCellTypes + old_entry];
    if (old_count == 0) {
        // Damaged DC (an entry in use with count 0, seen on the Vancouver map): the lock-step against the original
        // matches a wipe to 0xFF without a decrement, not the 0xFE fill of the normal release.
        std::fill_n(dr.begin() + static_cast<std::ptrdiff_t>(old_entry * kDrLevels), kDrLevels, kNoSprite);
    } else {
        old_count = static_cast<std::uint16_t>(old_count - 1U);
        if (static_cast<std::int16_t>(old_count) < 1) {
            std::fill_n(dr.begin() + static_cast<std::ptrdiff_t>(old_entry * kDrLevels), kDrLevels, std::uint8_t{0xFE});
            old_count = 0;
        }
    }
    ++dc[kCellTypes + new_entry];
    std::uint16_t& word = mr[index(x, y)];
    word = static_cast<std::uint16_t>((word & ~0x3FFU) | new_entry);
    OA4_LOG_TRACE("transport", "set_track_sprite ({}, {}) L{} = {:#04x}: entry {} -> {}", x, y, level, sprite,
                  old_entry, new_entry);
    return true;
}

}  // namespace oa4::sim::transport
