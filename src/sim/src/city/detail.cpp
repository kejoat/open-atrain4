#include "detail.hpp"

#include <algorithm>
#include <cstdlib>

#include "oa4/core/log.hpp"
#include "oa4/sim/city/buildings.hpp"
#include "oa4/sim/transport/movement.hpp"

namespace oa4::sim::city::detail {
namespace {

using transport::kCellTypes;
using transport::kDbLevels;
using transport::kDrLevels;
using transport::kMapSize;
using transport::kNoSprite;
using transport::MapLayers;

constexpr std::uint32_t kFlagFirst = 0x253D;
constexpr std::uint32_t kFlagLast = 0x2559;

}  // namespace

std::int16_t rr(City& city, const GameState& state, int lo, int hi) {
    if (city.rng == nullptr) {
        static bool reported = false;
        if (!reported) {
            reported = true;
            OA4_LOG_ERROR("city", "random_range({}, {}) without an attached Rng (City::rng); returning lo, no draw", lo,
                          hi);
        }
        return static_cast<std::int16_t>(lo);
    }
    return city.rng->random_range(static_cast<std::int16_t>(lo), static_cast<std::int16_t>(hi),
                                  Rng::game_clock_term(state.hour, state.sub_tick));
}

std::optional<std::size_t> lin(int x, int y) noexcept {
    const int i = y * kMapSize + x;
    if (i < 0 || i >= kMapSize * kMapSize) {
        return std::nullopt;
    }
    return static_cast<std::size_t>(i);
}

namespace {

constexpr std::int32_t kFarMa = 0x971C;
constexpr std::int32_t kFarMrPointer = 0x9718;
// The MR far pointer of the reference set-up, E400:0000, little-endian (1.12; every oracle snapshot).
constexpr std::array<std::uint8_t, 4> kMrPointerBytes{0x00, 0x00, 0x00, 0xE4};
// Row 128 (x = 0..128) lands on the far variables after MA, 5c31:D71C..D79C (1.12; every oracle snapshot): the MB
// and MH far pointers (E000:0000, EC00:0000), the outside A-IV holder D728 (City overload), the BIOS tick base D738
// (u32) and the DIP.DAT buffer D780; the other bytes are not modelled (read 0).
constexpr std::int32_t kFarAfterMa = 0xD71C;
constexpr std::array<std::uint8_t, 8> kMapPointerBytes{0x00, 0x00, 0x00, 0xE0, 0x00, 0x00, 0x00, 0xEC};
constexpr std::int32_t kFarOutsideHolder = 0xD728;
constexpr std::int32_t kFarTickBase = 0xD738;
constexpr std::int32_t kFarDipBuffer = 0xD780;

std::uint8_t ma_read_impl(const transport::Network& net, int x, int y) {
    const int i = y * kMapSize + x;
    if (i >= 0 && i < kMapSize * kMapSize) {
        return net.map.ma[static_cast<std::size_t>(i)];
    }
    const std::int32_t off = kFarMa + i;
    if (off >= kFarMrPointer && off < kFarMa) {
        return kMrPointerBytes[static_cast<std::size_t>(off - kFarMrPointer)];
    }
    if (i < 0 && off >= static_cast<std::int32_t>(transport::kFarAt)) {
        return net.far_byte(static_cast<std::uint32_t>(off));
    }
    if (off >= kFarAfterMa && off < kFarAfterMa + static_cast<std::int32_t>(kMapPointerBytes.size())) {
        return kMapPointerBytes[static_cast<std::size_t>(off - kFarAfterMa)];
    }
    OA4_LOG_DEBUG("city", "MA read of ({}, {}) at 5c31:{:04X} is not modelled, reading 0", x, y, off & 0xFFFF);
    return 0;
}

void ma_write_impl(transport::Network& net, int x, int y, std::uint8_t value) {
    const int i = y * kMapSize + x;
    if (i >= 0 && i < kMapSize * kMapSize) {
        net.map.ma[static_cast<std::size_t>(i)] = value;
        return;
    }
    const std::int32_t off = kFarMa + i;
    if (i < 0 && off >= static_cast<std::int32_t>(transport::kFarAt) && off < kFarMrPointer) {
        // The original's stray write lands in a vehicle record (quirk; Vancouver: (19, -1) is car count n of slot 50).
        OA4_LOG_DEBUG("city", "MA write {:#04x} of ({}, {}) lands in AT at 5c31:{:04X}", value, x, y, off);
        (void)net.set_far_byte(static_cast<std::uint32_t>(off), value);
        return;
    }
    // Not emulated: the original would corrupt its own state there (rng.md "Out-of-range results").
    const char* what = "an unmodelled variable";
    if (off >= kFarMrPointer && off < kFarMa) {
        what = "the MR far pointer";
    } else if (off >= kFarAfterMa && off < kFarAfterMa + static_cast<std::int32_t>(kMapPointerBytes.size())) {
        what = "the MB / MH far pointer";
    } else if (off >= kFarTickBase && off < kFarTickBase + 4) {
        what = "the BIOS tick base of the random term";
    } else if (off >= kFarDipBuffer && off < kFarDipBuffer + 32) {
        what = "the DIP.DAT buffer (options, no simulation effect)";
    }
    OA4_LOG_WARN("city", "MA write {:#04x} of ({}, {}) at 5c31:{:04X} would change {} in the original; skipped", value,
                 x, y, off & 0xFFFF, what);
}

}  // namespace

std::array<int, 4> corners(const MapLayers& map, int x, int y) {
    const auto h = [&](int cx, int cy) {
        return map.height_raw(std::clamp(cx, 0, kMapSize - 1), std::clamp(cy, 0, kMapSize - 1)) & 0x3F;
    };
    const int xs = x + (y & 1);
    return {h(xs, y - 1), h(x, y), h(x + 1, y), h(xs, y + 1)};
}

int ground_level(const MapLayers& map, int x, int y) {
    const auto c = corners(map, x, y);
    return *std::ranges::min_element(c) / 4;
}

bool flat(const MapLayers& map, int x, int y) {
    const auto c = corners(map, x, y);
    return c[0] == c[1] && c[1] == c[2] && c[2] == c[3];
}

int material_cell(City& city, int x, int y, int level, int amount, bool take, std::uint8_t target, bool dry) {
    MapLayers& map = city.net->map;
    if (!MapLayers::inside(x, y) || amount <= 0) {
        return 0;
    }
    amount = std::min(amount, 4);
    if (!take && reserved(city, x, y)) {
        return 0;  // a reserved site (transport.md 3.8.5i) gets no material pile
    }
    const std::array<int, 2> levels =
        level < 3 ? std::array<int, 2>{level, level + 1} : std::array<int, 2>{map.ground_level(x, y), 2};
    // Pile step per level returns the units it could not move; the rest goes to the second level (1b60:03aa).
    int rest = amount;
    for (const int lv : levels) {
        if (rest <= 0) {
            break;
        }
        const std::uint8_t ground = map.cell_sprite(x, y, lv);
        const bool usable = take ? (ground == 0x01 || ground == 0x0B) : ground == target;
        if (!usable) {
            continue;
        }
        const std::uint8_t pile = map.track_sprite(x, y, lv);
        int stock = 0;
        if (pile >= 0xFB && pile <= 0xFE) {
            stock = pile - 0xFA;
        } else if (pile != kNoSprite) {
            continue;  // a track piece occupies the level
        }
        int moved = take ? std::min(rest, stock) : std::min(rest, 4 - stock);
        if (moved > 0 && !dry) {
            const int now = take ? stock - moved : stock + moved;
            if (!map.set_track_sprite(x, y, lv, static_cast<std::uint8_t>(now == 0 ? kNoSprite : 0xFA + now))) {
                moved = 0;
            }
        }
        rest -= moved;
    }
    return amount - rest;
}

int material_ring(City& city, int x, int y, int level, int amount, bool take, int radius, std::uint8_t target) {
    const bool dry = amount < 0;
    int remaining = std::abs(amount);
    int d = 1;
    for (int ring = 1; ring <= radius && remaining > 0; ++ring) {
        for (int leg = 0; leg < 2 && remaining > 0; ++leg) {
            for (int step = 0; step < ring && remaining > 0; ++step) {
                const transport::Cell c = transport::neighbour(city.net->tables, x, y, d);
                x = c.x;
                y = c.y;
                remaining -= material_cell(city, x, y, level, std::min(remaining, 4), take, target, dry);
            }
            d = (d + 2) & 7;
        }
    }
    return remaining;
}

bool flag(const City& city, const GameState& state, std::uint32_t ds) {
    if (ds == 0x253F) {
        return state.flag_bank_closed;
    }
    if (ds == 0x2547) {
        return state.flag_loan_surcharge;
    }
    if (ds < kFlagFirst || ds > kFlagLast) {
        OA4_LOG_ERROR("city", "news flag DS:{:#06x} outside 0x253D..0x2559", ds);
        return false;
    }
    return city.state.news.flag[ds - kFlagFirst] != 0;
}

void set_flag(City& city, GameState& state, std::uint32_t ds, bool on) {
    if (ds == 0x253F) {
        state.flag_bank_closed = on;
    } else if (ds == 0x2547) {
        state.flag_loan_surcharge = on;
    } else if (ds >= kFlagFirst && ds <= kFlagLast) {
        city.state.news.flag[ds - kFlagFirst] = on ? 1 : 0;
    } else {
        OA4_LOG_ERROR("city", "news flag DS:{:#06x} outside 0x253D..0x2559", ds);
    }
}

}  // namespace oa4::sim::city::detail

namespace oa4::sim::city {

std::uint8_t ma_read(const transport::Network& net, int x, int y) {
    return detail::ma_read_impl(net, x, y);
}

void ma_write(transport::Network& net, int x, int y, std::uint8_t value) {
    detail::ma_write_impl(net, x, y, value);
}

std::uint8_t ma_read(const City& city, int x, int y) {
    const std::int32_t off = detail::kFarMa + y * transport::kMapSize + x;
    if (off == detail::kFarOutsideHolder || off == detail::kFarOutsideHolder + 1) {
        const unsigned shift = off == detail::kFarOutsideHolder ? 0U : 8U;
        return static_cast<std::uint8_t>(city.state.market.outside_holder >> shift);
    }
    return ma_read(*city.net, x, y);
}

void ma_write(City& city, int x, int y, std::uint8_t value) {
    const std::int32_t off = detail::kFarMa + y * transport::kMapSize + x;
    if (off == detail::kFarOutsideHolder || off == detail::kFarOutsideHolder + 1) {
        // Row 128, x = 12 / 13: the outside A-IV holder (takeover check, 4.5) takes the byte.
        std::uint16_t& holder = city.state.market.outside_holder;
        const unsigned shift = off == detail::kFarOutsideHolder ? 0U : 8U;
        const auto before = holder;
        holder = static_cast<std::uint16_t>((holder & ~(0xFFU << shift)) | (static_cast<unsigned>(value) << shift));
        OA4_LOG_WARN("city", "MA write {:#04x} of ({}, {}) lands in the outside A-IV holder 5c31:D728: {} -> {}", value,
                     x, y, before, holder);
        return;
    }
    ma_write(*city.net, x, y, value);
}

using transport::kCellTypes;
using transport::kDbLevels;
using transport::kDrLevels;
using transport::kMapSize;
using transport::kNoSprite;
using transport::MapLayers;

std::uint8_t frame_byte(const MapLayers& map, std::uint32_t offset) {
    if (offset < 0x4000U) {
        return map.mb[offset];
    }
    if (offset < 0xC000U) {
        const std::uint16_t w = map.mr[(offset - 0x4000U) / 2U];
        return static_cast<std::uint8_t>((offset & 1U) != 0 ? w >> 8U : w & 0xFFU);
    }
    if (offset < 0x10000U) {
        return map.mh[offset - 0xC000U];
    }
    return kBeyondFrame;
}

std::uint8_t mb_read(const MapLayers& map, int x, int y) {
    return frame_byte(map, static_cast<std::uint32_t>(y * kMapSize + x) & 0xFFFFU);
}

std::uint16_t mr_read(const MapLayers& map, int x, int y) {
    const std::uint32_t o = (2U * static_cast<std::uint32_t>(y * kMapSize + x)) & 0xFFFFU;
    return static_cast<std::uint16_t>(frame_byte(map, 0x4000U + o) | (frame_byte(map, 0x4000U + o + 1U) << 8U));
}

unsigned type_read(const MapLayers& map, int x, int y) {
    return mb_read(map, x, y) | (((mr_read(map, x, y) >> 12U) & 3U) << 8U);
}

std::uint8_t db_read(const MapLayers& map, std::size_t i) {
    constexpr std::size_t kDb = kCellTypes * static_cast<std::size_t>(kDbLevels);
    constexpr std::size_t kDc = 2 * (kCellTypes + transport::kTrackEntries);
    if (i < kDb) {
        return map.db[i];
    }
    if (i < kDb + kDc) {
        const std::uint16_t w = map.dc[(i - kDb) / 2];
        return static_cast<std::uint8_t>(((i - kDb) & 1U) != 0 ? w >> 8U : w & 0xFFU);
    }
    return i - kDb - kDc < map.dr.size() ? map.dr[i - kDb - kDc] : kNoSprite;
}

std::uint8_t sprite_at(const MapLayers& map, int x, int y, int level) {
    if (level < 0 || level >= kDbLevels) {
        return kNoSprite;
    }
    if (map.extended() && MapLayers::inside(x, y)) {
        // Unlimited catalogue (M9.16): rows >= 512 have no place in the original's memory frame.
        return map.cell_sprite(x, y, level);
    }
    return db_read(map, static_cast<std::size_t>(type_read(map, x, y)) * kDbLevels + static_cast<std::size_t>(level));
}

std::uint8_t track_at(const MapLayers& map, int x, int y, int level) {
    if (level < 0 || level >= kDrLevels) {
        return kNoSprite;
    }
    const std::size_t entry = mr_read(map, x, y) & 0x3FFU;
    return map.dr[entry * kDrLevels + static_cast<std::size_t>(level)];
}

int landclass_at(const MapLayers& map, int x, int y) {
    return static_cast<int>((mr_read(map, x, y) >> 10U) & 3U);
}

bool set_sprite(MapLayers& map, int x, int y, int level, std::uint8_t sprite) {
    if (!MapLayers::inside(x, y) || level < 0 || level >= kDbLevels) {
        OA4_LOG_DEBUG("city", "set_sprite: cell ({}, {}) level {} outside the map; refused like the original", x, y,
                      level);
        return false;
    }
    return map.set_cell_sprite(x, y, level, sprite);
}

bool set_track(MapLayers& map, int x, int y, int level, std::uint8_t sprite) {
    if (!MapLayers::inside(x, y)) {
        OA4_LOG_DEBUG("city", "set_track: cell ({}, {}) outside the map; refused like the original", x, y);
        return false;
    }
    return map.set_track_sprite(x, y, level, sprite);
}

}  // namespace oa4::sim::city
