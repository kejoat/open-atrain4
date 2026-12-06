#include "oa4/editor/ground.hpp"

#include <algorithm>

#include "oa4/editor/catalogue.hpp"
#include "oa4/editor/tower.hpp"

namespace oa4::editor {

namespace tr = sim::transport;

namespace {

constexpr std::uint8_t kOpenLand = 0x00;
constexpr std::uint8_t kOwnLand = 0x01;
constexpr std::uint8_t kField = 0xB3;
constexpr std::uint8_t kForest = 0xB8;
constexpr std::uint8_t kHouses = 0xBD;
constexpr std::uint8_t kApartments = 0xBC;
constexpr std::uint8_t kFactoryYard = 0x0B;
constexpr std::size_t kNormalLevel = 3;  // normal ground; levels 0..2 are underground

// The four corner heights of a cell in quarter levels (maps.md "Corner heights", the reads clamped like the game's).
std::array<int, 4> corners(const tr::MapLayers& m, int x, int y) {
    const auto h = [&](int cx, int cy) {
        return m.height_raw(std::clamp(cx, 0, tr::kMapSize - 1), std::clamp(cy, 0, tr::kMapSize - 1)) & 0x3F;
    };
    const int xs = x + (y & 1);
    return {h(xs, y - 1), h(x, y), h(x + 1, y), h(xs, y + 1)};
}

bool other_ground(std::uint8_t s) noexcept {
    return (s >= 0x04 && s <= 0x06) || s == 0x09 || s == 0x0A;
}

// What a painted surface may replace on the ground level: nothing, soil, a surface, an unused ground picture.
bool replaceable(std::uint8_t s) noexcept {
    return s == tr::kNoSprite || s == kSoil || surface_of_sprite(s).has_value() || other_ground(s);
}

CellKind kind_of(std::uint8_t s) noexcept {
    if (s == tr::kNoSprite) {
        return CellKind::empty;
    }
    if (const auto surface = surface_of_sprite(s)) {
        switch (*surface) {
            case Surface::open_land:
                return CellKind::open_land;
            case Surface::field:
                return CellKind::field;
            case Surface::forest:
                return CellKind::forest;
            case Surface::own_land:
                return CellKind::own_land;
            case Surface::houses:
                return CellKind::houses;
            case Surface::apartments:
                return CellKind::apartments;
        }
    }
    if (s == kSoil) {
        return CellKind::slope;
    }
    if (s == 0x34 || s == 0x35) {
        return CellKind::water;
    }
    if (other_ground(s)) {
        return CellKind::other_ground;
    }
    if (is_tower_sprite(s)) {
        return CellKind::tower;
    }
    if (s == 0x38 || s == 0x3B) {
        return CellKind::factory;
    }
    if (s == kFactoryYard) {
        return CellKind::factory_yard;
    }
    return CellKind::building;
}

}  // namespace

std::uint8_t surface_sprite(Surface s) noexcept {
    switch (s) {
        case Surface::open_land:
            return kOpenLand;
        case Surface::field:
            return kField;
        case Surface::forest:
            return kForest;
        case Surface::own_land:
            return kOwnLand;
        case Surface::houses:
            return kHouses;
        case Surface::apartments:
            return kApartments;
    }
    return kOpenLand;
}

std::optional<Surface> surface_of_sprite(std::uint8_t sprite) noexcept {
    switch (sprite) {
        case kOpenLand:
            return Surface::open_land;
        case kField:
            return Surface::field;
        case kForest:
            return Surface::forest;
        case kOwnLand:
            return Surface::own_land;
        case kHouses:
            return Surface::houses;
        case kApartments:
            return Surface::apartments;
        default:
            return std::nullopt;
    }
}

std::string_view surface_name(Surface s) noexcept {
    switch (s) {
        case Surface::open_land:
            return "open land";
        case Surface::field:
            return "field";
        case Surface::forest:
            return "forest";
        case Surface::own_land:
            return "own land";
        case Surface::houses:
            return "houses";
        case Surface::apartments:
            return "apartment blocks";
    }
    return "?";
}

std::string_view cell_kind_name(CellKind k) noexcept {
    switch (k) {
        case CellKind::empty:
            return "empty";
        case CellKind::open_land:
            return "open land";
        case CellKind::field:
            return "field";
        case CellKind::forest:
            return "forest";
        case CellKind::own_land:
            return "own land";
        case CellKind::slope:
            return "slope";
        case CellKind::water:
            return "water";
        case CellKind::other_ground:
            return "other ground";
        case CellKind::houses:
            return "houses";
        case CellKind::apartments:
            return "apartment blocks";
        case CellKind::tower:
            return "tower";
        case CellKind::factory:
            return "factory";
        case CellKind::factory_yard:
            return "factory yard";
        case CellKind::building:
            return "building";
    }
    return "?";
}

bool flat_cell(const tr::MapLayers& map, int x, int y) {
    const auto c = corners(map, x, y);
    return c[0] == c[1] && c[1] == c[2] && c[2] == c[3];
}

CellInfo describe_cell(const tr::MapLayers& map, int x, int y) {
    CellInfo info;
    if (!tr::MapLayers::inside(x, y)) {
        return info;
    }
    info.level = map.ground_level(x, y);
    info.flat = flat_cell(map, x, y);
    info.stage = static_cast<std::int32_t>(map.mr[tr::MapLayers::index(x, y)] >> 14U);
    const Stack stack = cell_stack(map, x, y);
    for (int l = tr::kDbLevels - 1; l >= 0; --l) {
        if (stack[static_cast<std::size_t>(l)] != tr::kNoSprite) {
            info.top = l;
            info.sprite = stack[static_cast<std::size_t>(l)];
            break;
        }
    }
    info.kind = kind_of(info.sprite);
    for (int l = 0; l < tr::kDrLevels; ++l) {
        if (map.track_sprite(x, y, l) == tr::kNoSprite) {
            continue;
        }
        if (l < info.level) {
            info.underground = true;
        } else if (l > info.level) {
            info.elevated = true;
        } else {
            info.track = true;
        }
    }
    return info;
}

SurfacePlan surface_commands(const tr::MapLayers& map, int x, int y, Surface s, std::int32_t stage,
                             const SurfaceOptions& o) {
    SurfacePlan plan;
    if (!tr::MapLayers::inside(x, y)) {
        plan.refusal = SurfaceRefusal::outside;
        return plan;
    }
    plan.cell = describe_cell(map, x, y);
    const CellInfo& c = plan.cell;
    if (c.kind == CellKind::water) {
        plan.refusal = SurfaceRefusal::water;
        return plan;
    }
    const auto level = static_cast<std::size_t>(c.level);
    Stack stack = cell_stack(map, x, y);
    for (std::size_t l = level + 1; l < stack.size(); ++l) {
        if (stack[l] != tr::kNoSprite) {
            plan.refusal = SurfaceRefusal::building;
            return plan;
        }
    }
    if (!replaceable(stack[level])) {
        plan.refusal = SurfaceRefusal::building;
        return plan;
    }
    if (!c.flat) {
        plan.refusal = SurfaceRefusal::not_flat;
        return plan;
    }
    stack[level] = surface_sprite(s);
    for (std::size_t l = 0; l < level; ++l) {
        // Soil below the surface, as on every flat cell of the shipped maps. The underground levels 0..2 keep what
        // they hold (passages, tunnels, "L1:00"/"L1:01" of the shipped maps); a surface left on a level >= 3 below a
        // raised ground is soil now.
        if (stack[l] == tr::kNoSprite || (l >= kNormalLevel && replaceable(stack[l]))) {
            stack[l] = kSoil;
        }
    }
    const bool new_stack = stack != cell_stack(map, x, y);
    const std::int32_t want_stage = std::clamp(stage, 0, 3);
    const bool new_stage = s == Surface::forest && c.stage != want_stage;
    if (!new_stack && !new_stage) {
        return plan;  // already there
    }
    if (c.track && !o.under_track) {
        plan.refusal = SurfaceRefusal::track;
        return plan;
    }
    if (new_stack) {
        plan.commands.emplace_back(SetCellStack{.x = x, .y = y, .stack = stack_to_hex(stack)});
    }
    if (new_stage) {
        plan.commands.emplace_back(SetCropStage{.x = x, .y = y, .stage = want_stage});
    }
    return plan;
}

std::optional<SurfacePick> pick_surface(const tr::MapLayers& map, int x, int y) {
    const CellInfo c = describe_cell(map, x, y);
    if (c.top != c.level) {
        return std::nullopt;  // a sprite above the ground (or none on it): not a surface
    }
    const std::optional<Surface> s = surface_of_sprite(c.sprite);
    if (!s) {
        return std::nullopt;
    }
    return SurfacePick{.surface = *s, .stage = *s == Surface::forest ? c.stage : 3};
}

}  // namespace oa4::editor
