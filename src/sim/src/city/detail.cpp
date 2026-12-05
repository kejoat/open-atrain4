#include "detail.hpp"

#include <algorithm>
#include <cstdlib>

#include "oa4/core/log.hpp"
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

std::uint16_t cell_type_at(const MapLayers& map, std::size_t i) {
    return static_cast<std::uint16_t>(map.mb[i] + (((map.mr[i] >> 12U) & 3U) << 8U));
}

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

std::uint8_t sprite_at(const MapLayers& map, int x, int y, int level) {
    const auto i = lin(x, y);
    if (!i || level < 0 || level >= kDbLevels) {
        return kNoSprite;
    }
    return map.db[static_cast<std::size_t>(cell_type_at(map, *i)) * kDbLevels + static_cast<std::size_t>(level)];
}

std::uint8_t track_at(const MapLayers& map, int x, int y, int level) {
    const auto i = lin(x, y);
    if (!i || level < 0 || level >= kDrLevels) {
        return kNoSprite;
    }
    const std::size_t entry = map.mr[*i] & 0x3FFU;
    return map.dr[entry * kDrLevels + static_cast<std::size_t>(level)];
}

int landclass_at(const MapLayers& map, int x, int y) {
    const auto i = lin(x, y);
    return i ? static_cast<int>((map.mr[*i] >> 10U) & 3U) : 0;
}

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

bool set_sprite(MapLayers& map, int x, int y, int level, std::uint8_t sprite) {
    const auto i = lin(x, y);
    if (!i || level < 0 || level >= kDbLevels) {
        OA4_LOG_WARN("city", "set_sprite: cell ({}, {}) level {} is outside the map buffer; not changed", x, y, level);
        return false;
    }
    return map.set_cell_sprite(static_cast<int>(*i % kMapSize), static_cast<int>(*i / kMapSize), level, sprite);
}

bool set_track(MapLayers& map, int x, int y, int level, std::uint8_t sprite) {
    const auto i = lin(x, y);
    if (!i) {
        OA4_LOG_WARN("city", "set_track: cell ({}, {}) is outside the map buffer; not changed", x, y);
        return false;
    }
    return map.set_track_sprite(static_cast<int>(*i % kMapSize), static_cast<int>(*i / kMapSize), level, sprite);
}

int material_cell(City& city, int x, int y, int level, int amount, bool take, std::uint8_t target, bool dry) {
    MapLayers& map = city.net->map;
    if (!MapLayers::inside(x, y) || amount <= 0) {
        return 0;
    }
    amount = std::min(amount, 4);
    const std::array<int, 2> levels =
        level < 3 ? std::array<int, 2>{level, level + 1} : std::array<int, 2>{map.ground_level(x, y), 2};
    for (const int lv : levels) {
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
            return 0;  // a track piece occupies the level
        }
        int moved = take ? std::min(amount, stock) : std::min(amount, 4 - stock);
        if (moved > 0 && !dry) {
            const int now = take ? stock - moved : stock + moved;
            if (!map.set_track_sprite(x, y, lv, static_cast<std::uint8_t>(now == 0 ? kNoSprite : 0xFA + now))) {
                moved = 0;
            }
        }
        return moved;
    }
    return 0;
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
