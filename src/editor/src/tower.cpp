#include "oa4/editor/tower.hpp"

#include <algorithm>
#include <array>
#include <format>

#include "oa4/editor/catalogue.hpp"
#include "oa4/sim/city/buildings.hpp"

namespace oa4::editor {

namespace tr = sim::transport;
namespace ct = sim::city;

namespace {

constexpr std::uint8_t kBareLot = 0x00;
constexpr std::uint8_t kOwnLand = 0x01;
// Categories whose entries belong to tower sprites: 12 / 13 (0x96 / 0x97) and the three tower classes.
constexpr std::array<unsigned, 5> kTowerCategories{12, 13, 18, 19, 20};
// Fresh entry as the building tool writes it (1177:138a): counter 2, last year 100.
constexpr std::uint16_t kNewCounter = 2;
constexpr std::uint16_t kNewLast = 100;

Result refuse(Refusal r, std::string message) {
    Result out;
    out.refusal = r;
    out.message = std::move(message);
    return out;
}

int find_entry(const ct::Subsidiaries& subs, unsigned c, int x, int y) {
    const unsigned first = subs.first(c);
    for (unsigned k = 0; k < subs.count[c]; ++k) {
        if (subs.x[first + k] == x && subs.y[first + k] == y) {
            return static_cast<int>(k);
        }
    }
    return -1;
}

// Number of tower-category entries at (x, y).
int tower_entries(const ct::Subsidiaries& subs, int x, int y) {
    int n = 0;
    for (const unsigned c : kTowerCategories) {
        n += find_entry(subs, c, x, y) >= 0 ? 1 : 0;
    }
    return n;
}

// Removes every tower-category entry at (x, y) except the one of `keep` (-1: none). subsidiary_free clears MA bit 3 of
// the cell for 18..20; the caller writes MA afterwards.
void drop_entries(ct::City& city, int x, int y, int keep) {
    for (const unsigned c : kTowerCategories) {
        if (static_cast<int>(c) == keep) {
            continue;
        }
        const int k = find_entry(city.state.subs, c, x, y);
        if (k >= 0) {
            city.state.subs.remove(c, static_cast<unsigned>(k), city.net->map);
        }
    }
}

bool is_free_ground(std::uint8_t s) noexcept {
    // What a tower may replace at level L: ground (0..6), the buildable mode-1 ids and nothing, or a tower itself.
    return s <= 0x06 || s == 0xB3 || s == 0xBC || s == 0xBD || s == tr::kNoSprite || is_tower_sprite(s);
}

}  // namespace

TowerState tower_state(std::uint8_t ma) noexcept {
    return {.built = ma & 7, .target = (ma >> 4) & 7, .growing = (ma & 0x80) != 0, .protect = (ma & 0x08) != 0};
}

std::uint8_t tower_ma(const TowerState& s) noexcept {
    return static_cast<std::uint8_t>((s.growing ? 0x80 : 0) | ((s.target & 7) << 4) | (s.protect ? 0x08 : 0) |
                                     (s.built & 7));
}

int tower_category(std::uint8_t sprite) noexcept {
    return is_tower_sprite(sprite) ? ct::building_category(sprite) : -1;
}

TowerStoreys tower_storeys(const ct::City& city, std::uint8_t sprite, Strictness s) {
    if (is_landmark(sprite)) {
        // Fallbacks without the EXE tables: the heights of every shipped map.
        int n = ct::tower_table_storeys(city, sprite);
        if (n < 1 || n > 8) {
            n = sprite == 0x96 ? 5 : 3;
        }
        return {.min = n, .max = n, .fixed = true};
    }
    if (s == Strictness::format_only || city.net == nullptr) {
        return {};
    }
    int most = ct::tower_height_limit(city, sprite);
    if (sprite >= 0x98 && sprite <= 0x9F) {
        // Town growth (tower_start): target index up to flag + landclass - 4, landclass <= 3.
        most = std::max(most, static_cast<int>(city.tables.tower_flag(static_cast<unsigned>(sprite - 0x98))));
    }
    return {.min = 1, .max = most < 1 || most > 8 ? 8 : most, .fixed = false};
}

SetTower clamp_tower(const ct::City& city, SetTower t, Strictness s) {
    const TowerStoreys r = tower_storeys(city, static_cast<std::uint8_t>(t.sprite), s);
    if (r.fixed) {
        t.built = r.max - 1;
        t.target = r.max - 1;
        return t;
    }
    t.target = std::clamp(t.target, r.min - 1, r.max - 1);
    t.built = std::clamp(t.built, 0, t.target);
    return t;
}

std::optional<int> tower_level(const tr::MapLayers& map, int x, int y) {
    for (int level = 0; level < tr::kDbLevels; ++level) {
        if (is_tower_sprite(map.cell_sprite(x, y, level))) {
            return level;
        }
    }
    return std::nullopt;
}

std::vector<std::string> tower_problems(const tr::MapLayers& map, const ct::Subsidiaries& subs) {
    std::vector<std::string> out;
    const auto add = [&out](std::string s) {
        if (out.size() < 20) {
            out.push_back(std::move(s));
        }
    };
    for (int y = 0; y < tr::kMapSize; ++y) {
        for (int x = 0; x < tr::kMapSize; ++x) {
            const std::optional<int> level = tower_level(map, x, y);
            const std::uint8_t ma = map.ma[tr::MapLayers::index(x, y)];
            if (!level) {
                continue;  // entries on other cells are judged below; a player building of another kind is not ours
            }
            const int cat = tower_category(map.cell_sprite(x, y, *level));
            const bool protect = (ma & 0x08) != 0;
            const int have = tower_entries(subs, x, y);
            if (protect) {
                if (cat < 0 || find_entry(subs, static_cast<unsigned>(cat), x, y) < 0) {
                    add(std::format("({}, {}): MA 0x{:02x} protected but no subsidiary entry of category {}", x, y, ma,
                                    cat));
                } else if (have != 1) {
                    add(std::format("({}, {}): {} tower subsidiary entries on one cell", x, y, have));
                }
            } else if (have > 0) {
                add(std::format("({}, {}): MA 0x{:02x} not protected but {} subsidiary entries", x, y, ma, have));
            }
        }
    }
    for (const unsigned c : {18U, 19U, 20U}) {
        const unsigned first = subs.first(c);
        for (unsigned k = 0; k < subs.count[c]; ++k) {
            const int x = subs.x[first + k];
            const int y = subs.y[first + k];
            const std::optional<int> level = tr::MapLayers::inside(x, y) ? tower_level(map, x, y) : std::nullopt;
            if (!level || tower_category(map.cell_sprite(x, y, *level)) != static_cast<int>(c)) {
                add(std::format("subsidiary category {} at ({}, {}) has no tower of that category", c, x, y));
            }
        }
    }
    return out;
}

namespace detail {

Result run_tower(const SetTower& c, ct::City& city) {
    tr::MapLayers& map = city.net->map;
    const auto bad = [&](const std::string& why) {
        return refuse(Refusal::invalid_argument,
                      std::format("set_tower ({}, {}) sprite {:#04x} built {} target {} growing {} protect {}: {}", c.x,
                                  c.y, c.sprite, c.built, c.target, c.growing, c.protect, why));
    };
    if (!tr::MapLayers::inside(c.x, c.y)) {
        return bad("outside the map");
    }
    if (c.sprite < kTowerFirst || c.sprite > kTowerLast) {
        return bad("sprite outside 0x96..0xA7");
    }
    const auto sprite = static_cast<std::uint8_t>(c.sprite);
    if (is_multi_cell_tower(sprite)) {
        return bad("sprites 0xA2..0xA6 cover extra cells: use the building tool");
    }
    if (c.built < 0 || c.built > 7 || c.target < 0 || c.target > 7 || (c.growing != 0 && c.growing != 1) ||
        (c.protect != 0 && c.protect != 1)) {
        return bad("built and target are 0..7, growing and protect 0 or 1");
    }
    if (c.built > c.target) {
        return bad("built exceeds the target (rule B-TOWER-GROWTH: the hourly scan would never grow it)");
    }
    const int cat = tower_category(sprite);
    if (c.protect != 0 && cat < 0) {
        return bad("this sprite has no subsidiary category, so it cannot be protected");
    }
    for (int level = 0; level < tr::kDrLevels; ++level) {
        if (map.track_sprite(c.x, c.y, level) != tr::kNoSprite) {
            return refuse(Refusal::occupied,
                          std::format("set_tower ({}, {}): the cell has track level {}", c.x, c.y, level));
        }
    }
    const int existing = tower_level(map, c.x, c.y).value_or(-1);
    const int level = existing >= 0 ? existing : map.ground_level(c.x, c.y);
    Stack stack = cell_stack(map, c.x, c.y);
    for (int l = 0; l < tr::kDbLevels; ++l) {
        const std::uint8_t s = stack[static_cast<std::size_t>(l)];
        if (l == level ? !is_free_ground(s) : (l > level ? s != tr::kNoSprite : false)) {
            return refuse(Refusal::occupied,
                          std::format("set_tower ({}, {}): sprite {:#04x} at level {} is in the way", c.x, c.y, s, l));
        }
    }
    // F-TOWER-RANGE: drawn storeys and the roof stay within levels 0..15, also at the target height.
    const int top = level + std::max(c.built, c.target) + 2;
    if (top > 15) {
        return bad(std::format("the roof would reach level {} (max 15)", top - 1));
    }
    // Room for the entry (entries of other tower categories on the cell go first).
    ct::Subsidiaries& subs = city.state.subs;
    const bool need_entry = c.protect != 0 && find_entry(subs, static_cast<unsigned>(cat), c.x, c.y) < 0;
    int dropped = tower_entries(subs, c.x, c.y);
    if (c.protect != 0 && !need_entry) {
        --dropped;
    }
    if (need_entry && subs.total() - static_cast<unsigned>(dropped) >= ct::kSubsidiaries) {
        return refuse(Refusal::table_full, std::format("set_tower ({}, {}): the subsidiary table is full ({} of {})",
                                                       c.x, c.y, subs.total(), ct::kSubsidiaries));
    }
    stack[static_cast<std::size_t>(level)] = sprite;
    if (!set_cell_stack(map, c.x, c.y, stack)) {
        return refuse(Refusal::catalogue_full,
                      catalogue_full_message(map, std::format("set_tower ({}, {})", c.x, c.y)));
    }
    drop_entries(city, c.x, c.y, c.protect != 0 ? cat : -1);
    if (need_entry) {
        const int at =
            subs.alloc(static_cast<unsigned>(cat), static_cast<std::uint8_t>(c.x), static_cast<std::uint8_t>(c.y));
        subs.counter[static_cast<std::size_t>(at)] = kNewCounter;
        subs.last[static_cast<std::size_t>(at)] = kNewLast;
    }
    map.ma[tr::MapLayers::index(c.x, c.y)] =
        tower_ma({.built = c.built, .target = c.target, .growing = c.growing != 0, .protect = c.protect != 0});
    return {};
}

Result run_tower(const RemoveTower& c, ct::City& city) {
    tr::MapLayers& map = city.net->map;
    if (!tr::MapLayers::inside(c.x, c.y)) {
        return refuse(Refusal::invalid_argument, std::format("remove_tower ({}, {}): outside the map", c.x, c.y));
    }
    const std::optional<int> level = tower_level(map, c.x, c.y);
    if (!level) {
        return refuse(Refusal::invalid_argument, std::format("remove_tower ({}, {}): no tower here", c.x, c.y));
    }
    Stack stack = cell_stack(map, c.x, c.y);
    if (is_multi_cell_tower(stack[static_cast<std::size_t>(*level)])) {
        return refuse(Refusal::invalid_argument,
                      std::format("remove_tower ({}, {}): sprites 0xA2..0xA6 cover extra cells: use the building tool",
                                  c.x, c.y));
    }
    const bool was_protected = (map.ma[tr::MapLayers::index(c.x, c.y)] & 0x08) != 0;
    stack[static_cast<std::size_t>(*level)] = was_protected ? kOwnLand : kBareLot;
    if (!set_cell_stack(map, c.x, c.y, stack)) {
        return refuse(Refusal::catalogue_full,
                      catalogue_full_message(map, std::format("remove_tower ({}, {})", c.x, c.y)));
    }
    drop_entries(city, c.x, c.y, -1);
    map.ma[tr::MapLayers::index(c.x, c.y)] = 0;
    return {};
}

}  // namespace detail

}  // namespace oa4::editor
