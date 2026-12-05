#include "oa4/sim/city/land.hpp"

#include "detail.hpp"
#include "oa4/core/log.hpp"
#include "oa4/sim/transport/construction.hpp"

namespace oa4::sim::city {

int price_class(const City& city, int x, int y) {
    return transport::land_class_price(*city.net, x, y);
}

std::int32_t land_price(const City& city, int x, int y, int a, int b) {
    return transport::land_price(*city.net, x, y, a, b);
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
            sum += land_price(city, r, x, 1, 1);  // x and y swapped like the original (quirk)
        }
    }
    OA4_LOG_TRACE("city", "land row {}: {}", row, sum);
    return sum;
}

}  // namespace oa4::sim::city
