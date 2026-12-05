#include "oa4/sim/city/land.hpp"

#include <algorithm>
#include <array>

#include "detail.hpp"
#include "oa4/core/log.hpp"
#include "oa4/sim/transport/movement.hpp"

namespace oa4::sim::city {
namespace {

// 6a1a:0x4B18..0x4B27, the 16 bytes after the c2/c3 block array that the class reads for rows 128..135 (1.12, 2).
// They hold UI values; these are the bytes of the reference set-up, the vanilla substitute.
constexpr std::array<std::uint8_t, 16> kAfterBlocks{0x00, 0x00, 0x6A, 0x02, 0xF2, 0x01, 0x8F, 0x00,
                                                    0x17, 0x00, 0x00, 0x00, 0xC0, 0x01, 0xE0, 0x01};

// Byte at 6a1a:0x4818 + i: the arrays c1c0 (0x4818), c5c4 (0x4918), c3c2 (0x4A18) lie back to back, then kAfterBlocks.
std::uint8_t block_byte(const transport::CityInputs& in, int i) {
    if (i >= 0 && i < 256) {
        return in.a[static_cast<std::size_t>(i)];
    }
    if (i >= 256 && i < 512) {
        return in.c[static_cast<std::size_t>(i - 256)];
    }
    if (i >= 512 && i < 768) {
        return in.b[static_cast<std::size_t>(i - 512)];
    }
    if (i >= 768 && i < 784) {
        return kAfterBlocks[static_cast<std::size_t>(i - 768)];
    }
    OA4_LOG_ERROR("city", "price class: block byte {} outside the modelled DGROUP range; reading 0", i);
    return 0;
}

}  // namespace

int price_class(const City& city, int x, int y) {
    return price_class(*city.net, x, y);
}

int price_class(const transport::Network& net, int x, int y) {
    // No range check (2): the block index (y / 8) * 16 + x / 8 (C division) and the land class read past the map.
    const int blk = (y / 8) * 16 + x / 8;
    const std::uint8_t ab = block_byte(net.city, blk);
    const std::uint8_t cd = block_byte(net.city, 512 + blk);
    const int lc = detail::landclass_at(net.map, x, y);
    return std::min(15, (9 * lc + 2 * (ab & 15) + (ab >> 4U) + 3 * (cd & 15) + (cd >> 4U)) / 16 + 1);
}

std::int32_t land_price(const City& city, int x, int y, int a, int b) {
    return land_price(*city.net, x, y, a, b);
}

std::int32_t land_price(const transport::Network& net, int x, int y, int a, int b) {
    const transport::MapLayers& map = net.map;
    const transport::Tables& tt = net.tables;
    int sum = 0;
    int row_x = x;
    int row_y = y;
    for (int r = 0; r <= a && sum <= 3; ++r) {
        int cx = row_x;
        int cy = row_y;
        for (int i = 0; i <= b && sum <= 3; ++i) {
            if (detail::sprite_at(map, cx, cy, detail::ground_level(map, cx, cy)) != 1) {
                sum += price_class(net, cx, cy);
            }
            const transport::Cell n = transport::neighbour(tt, cx, cy, 5);
            cx = n.x;
            cy = n.y;
        }
        const transport::Cell n = transport::neighbour(tt, row_x, row_y, 3);
        row_x = n.x;
        row_y = n.y;
    }
    return std::min(sum, 3) * 100;
}

bool valued_cell(const City& city, int x, int y) {
    const transport::MapLayers& map = city.net->map;
    if (!transport::MapLayers::inside(x, y) || !detail::flat(map, x, y)) {
        return false;
    }
    const int l0 = detail::ground_level(map, x, y);
    const std::uint8_t sp = map.cell_sprite(x, y, l0);
    if (sp == transport::kNoSprite) {
        return false;
    }
    return map.track_sprite(x, y, l0) != transport::kNoSprite || sp == 0x01 || sp == 0x05 ||
           (sp >= 0xC8 && sp <= 0xD5) || (sp >= 0xD8 && sp <= 0xDF);
}

std::int32_t land_row_value(const City& city, unsigned row) {
    if (row > 127) {
        OA4_LOG_ERROR("city", "land_row_value: row {} outside 0..127", row);
        return 0;
    }
    const int r = static_cast<int>(row);
    std::int32_t sum = 0;
    for (int x = 0; x < 128; ++x) {
        if (valued_cell(city, x, r)) {
            // x and y swapped like the original (quirk)
            sum += city.net->rules.fix.land_valuation_xy ? land_price(city, x, r, 1, 1) : land_price(city, r, x, 1, 1);
        }
    }
    OA4_LOG_TRACE("city", "land row {}: {}", row, sum);
    return sum;
}

}  // namespace oa4::sim::city
