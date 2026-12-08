#include "oa4/editor/catalogue.hpp"

#include <algorithm>
#include <format>

#include "oa4/core/log.hpp"
#include "oa4/editor/terrain.hpp"
#include "oa4/editor/tower.hpp"
#include "oa4/save/catalogue_ext.hpp"

namespace oa4::editor {

namespace tr = sim::transport;
namespace ct = sim::city;

namespace {

constexpr std::size_t kWidth = static_cast<std::size_t>(tr::kDbLevels);
constexpr std::uint8_t kOwnLand = 0x01;
constexpr std::uint8_t kFactoryYard = 0x0B;
constexpr std::uint8_t kPileBase = 0xFA;  // 0xFB..0xFE = 1..4 units

Result refuse(Refusal r, std::string message) {
    Result out;
    out.refusal = r;
    out.message = std::move(message);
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

bool equal_row(const tr::MapLayers& map, std::size_t row, const Stack& s) {
    return std::equal(s.begin(), s.end(), map.db.begin() + static_cast<std::ptrdiff_t>(row * kWidth));
}

// Index of entry k of category c at (x, y), or -1.
int find_subsidiary(const ct::Subsidiaries& subs, unsigned c, int x, int y) {
    const unsigned first = subs.first(c);
    for (unsigned k = 0; k < subs.count[c]; ++k) {
        if (subs.x[first + k] == x && subs.y[first + k] == y) {
            return static_cast<int>(k);
        }
    }
    return -1;
}

}  // namespace

std::string stack_to_hex(const Stack& s) {
    std::string out;
    out.reserve(32);
    for (const std::uint8_t b : s) {
        out += std::format("{:02X}", b);
    }
    return out;
}

std::optional<Stack> stack_from_hex(std::string_view hex) {
    if (hex.size() != 2 * kWidth) {
        return std::nullopt;
    }
    Stack s{};
    for (std::size_t i = 0; i < kWidth; ++i) {
        const int hi = hex_digit(hex[2 * i]);
        const int lo = hex_digit(hex[2 * i + 1]);
        if (hi < 0 || lo < 0) {
            return std::nullopt;
        }
        s[i] = static_cast<std::uint8_t>(hi * 16 + lo);
    }
    return s;
}

std::string describe_stack(const Stack& s) {
    std::string out;
    for (std::size_t l = kWidth; l-- > 0;) {
        if (s[l] != tr::kNoSprite) {
            out += std::format("{}L{} {:02X}", out.empty() ? "" : "  ", l, s[l]);
        }
    }
    return out.empty() ? std::string{"empty"} : out;
}

Stack row_stack(const tr::MapLayers& map, std::size_t row) {
    Stack s{};
    s.fill(tr::kNoSprite);
    if (row < map.cell_types()) {
        std::copy_n(map.db.begin() + static_cast<std::ptrdiff_t>(row * kWidth), kWidth, s.begin());
    }
    return s;
}

Stack cell_stack(const tr::MapLayers& map, int x, int y) {
    return row_stack(map, map.cell_type(x, y));
}

CatalogueUsage catalogue_usage(const tr::MapLayers& map) {
    CatalogueUsage u;
    u.db_used = map.used_cell_types();
    for (std::size_t e = 1; e < tr::kTrackEntries; ++e) {
        u.dr_used += map.dc[tr::kCellTypes + e] != 0 ? 1U : 0U;
    }
    return u;
}

std::vector<CatalogueEntry> catalogue_entries(const tr::MapLayers& map) {
    std::vector<CatalogueEntry> out;
    for (std::size_t e = 1; e < map.cell_types(); ++e) {
        if (const std::uint16_t n = map.type_count(e); n != 0) {
            out.push_back({.row = static_cast<std::uint16_t>(e), .sprites = row_stack(map, e), .count = n});
        }
    }
    return out;
}

std::vector<CatalogueEntry> read_catalogue(const std::filesystem::path& folder, save::IoReport& report) {
    OA4_LOG_SCOPE("read_catalogue", "folder={}", folder.string());
    const save::SaveSet set = save::SaveSet::read(folder, save::SetKind::detect, report);
    tr::MapLayers map;
    // The rows of an unlimited catalogue (M9.16) are in OPENA4.JSON; a palette source may use them.
    if (const auto problem = save::load_map_layers(set, map, true)) {
        OA4_LOG_WARN("editor.io", "catalogue of {}: {}", folder.string(), *problem);
        return {};
    }
    std::vector<CatalogueEntry> out = catalogue_entries(map);
    OA4_LOG_DEBUG("editor.io", "catalogue of {}: {} stacks", folder.string(), out.size());
    return out;
}

std::vector<CellPos> cells_using(const tr::MapLayers& map, std::uint16_t row) {
    std::vector<CellPos> out;
    for (int y = 0; y < tr::kMapSize; ++y) {
        for (int x = 0; x < tr::kMapSize; ++x) {
            if (map.cell_type(x, y) == row) {
                out.push_back({x, y});
            }
        }
    }
    return out;
}

std::vector<std::string> catalogue_problems(const tr::MapLayers& map) {
    constexpr std::size_t kMax = 20;
    std::vector<std::string> out;
    const auto add = [&out](std::string s) {
        if (out.size() < kMax) {
            out.push_back(std::move(s));
        }
    };
    // Layout: DB rows 0..cell_types()-1, then the DR entries.
    const std::size_t rows = map.cell_types();
    std::vector<std::uint16_t> count(rows + tr::kTrackEntries, 0);
    for (int y = 0; y < tr::kMapSize; ++y) {
        for (int x = 0; x < tr::kMapSize; ++x) {
            const std::size_t i = tr::MapLayers::index(x, y);
            const std::uint16_t t = map.cell_type(x, y);
            if ((map.mr[i] & 0x2000U) != 0 || t >= rows) {
                add(std::format("cell ({}, {}): type {} outside the {} DB rows (MR 0x{:04x})", x, y, t, rows,
                                map.mr[i]));
                continue;
            }
            ++count[t];
            ++count[rows + map.track_entry(x, y)];
        }
    }
    for (std::size_t e = 0; e < count.size(); ++e) {
        const bool db = e < rows;
        const std::size_t row = db ? e : e - rows;
        const std::uint16_t stored = db ? map.type_count(e) : map.dc[tr::kCellTypes + row];
        if (count[e] != 0 && stored == 0) {
            add(std::format("{} row {}: used by {} cells but DC = 0", db ? "DB" : "DR", row, count[e]));
        } else if (count[e] != stored) {
            add(std::format("{} row {}: DC = {}, recount = {}", db ? "DB" : "DR", row, stored, count[e]));
        }
    }
    return out;
}

std::optional<std::size_t> plan_row(const tr::MapLayers& map, const Stack& stack, bool* fresh) {
    if (fresh != nullptr) {
        *fresh = false;
    }
    const std::size_t rows = map.cell_types();
    for (std::size_t e = 0; e < rows; ++e) {
        if ((e == 0 || map.type_count(e) != 0) && equal_row(map, e, stack)) {
            return e;
        }
    }
    for (std::size_t e = 1; e < rows; ++e) {
        if (map.type_count(e) == 0) {
            if (fresh != nullptr) {
                *fresh = true;
            }
            return e;
        }
    }
    if (map.unlimited_catalogue && rows < tr::kMaxCellTypes) {
        if (fresh != nullptr) {
            *fresh = true;
        }
        return rows;  // a new row at the end (M9.16)
    }
    return std::nullopt;
}

std::string catalogue_full_message(const tr::MapLayers& map, std::string_view what) {
    const CatalogueUsage u = catalogue_usage(map);
    if (map.unlimited_catalogue) {
        return std::format("{}: the unlimited cell catalogue reached its cap ({} of {} rows; DR {} of {})", what,
                           map.cell_types(), tr::kMaxCellTypes, u.dr_used, kDrUsable);
    }
    return std::format(
        "{}: the cell catalogue is full ({} of {} stacks in use, DB {} rows incl. the void row; DR {} "
        "of {})",
        what, u.db_used, kDbUsable, kDbRows, u.dr_used, kDrUsable);
}

bool set_cell_stack(tr::MapLayers& map, int x, int y, const Stack& stack) {
    if (!tr::MapLayers::inside(x, y)) {
        return false;
    }
    const std::size_t t = map.cell_type(x, y);
    if (t >= map.cell_types()) {
        OA4_LOG_ERROR("editor.cmd", "set_cell_stack: cell ({}, {}) has type {} outside the catalogue", x, y, t);
        return false;
    }
    bool fresh = false;
    const std::optional<std::size_t> k = plan_row(map, stack, &fresh);
    if (!k) {
        return false;
    }
    if (*k == t) {
        return true;
    }
    if (*k == map.cell_types()) {
        // Unlimited catalogue (M9.16): a new row at the end.
        map.db.resize(map.db.size() + kWidth, tr::kNoSprite);
        map.dcx.resize(map.cell_types() - tr::kCellTypes, 0);
    }
    const auto count = [&map](std::size_t row) -> std::uint16_t& {
        return row < tr::kCellTypes ? map.dc[row] : map.dcx[row - tr::kCellTypes];
    };
    count(t) = static_cast<std::uint16_t>(count(t) - 1U);
    if (static_cast<std::int16_t>(count(t)) < 1) {
        std::fill_n(map.db.begin() + static_cast<std::ptrdiff_t>(t * kWidth), 12, tr::kNoSprite);
        count(t) = 0;
    }
    if (fresh) {
        std::copy(stack.begin(), stack.end(), map.db.begin() + static_cast<std::ptrdiff_t>(*k * kWidth));
        count(*k) = 1;
    } else {
        ++count(*k);
    }
    map.store_cell_type(x, y, *k);
    map.trim_rows();
    OA4_LOG_TRACE("editor.cmd", "set_cell_stack ({}, {}): type {} -> {}{}", x, y, t, *k, fresh ? " (new row)" : "");
    return true;
}

SpriteVariant sprite_variant(std::uint8_t s) noexcept {
    switch (s) {
        case 0x30:
        case 0x31:
        case 0x32:
            return SpriteVariant::scatter;
        case 0xB8:
            return SpriteVariant::crop;
        case 0xB3:
        case 0xBC:
        case 0xBD:
            return SpriteVariant::coordinate;
        case 0xAA:
        case 0xAB:
        case 0xAC:
        case 0xAE:
        case 0xAF:
        case 0xB2:
        case 0xBE:
        case 0xBF:
            return SpriteVariant::multi_cell;
        default:
            return SpriteVariant::none;
    }
}

std::string_view variant_name(SpriteVariant v) noexcept {
    switch (v) {
        case SpriteVariant::none:
            return "";
        case SpriteVariant::scatter:
            return "scatter";
        case SpriteVariant::coordinate:
            return "by coordinates";
        case SpriteVariant::crop:
            return "forest stage";
        case SpriteVariant::multi_cell:
            return "multi-cell";
    }
    return "";
}

std::vector<BuildingChoice> building_choices(const ct::City& city) {
    std::vector<BuildingChoice> out;
    for (const int tool : {10, 11, 12, 13, 14, 15, 16, 17, 18, ct::kAirportTool, ct::kPortTool}) {
        for (int group = 0; group < (tool == 18 ? 3 : 1); ++group) {
            for (int variant = 0; variant < 16; ++variant) {
                const ct::BuildingKind k = ct::building_kind(city, tool, variant, group);
                if (k.cls != ct::BuildingClass::none) {
                    out.push_back({.tool = tool,
                                   .variant = variant,
                                   .group = group,
                                   .id = k.id,
                                   .cls = k.cls,
                                   .snap = ct::cursor_snap(city, tool, variant)});
                }
            }
        }
    }
    return out;
}

namespace {

constexpr std::int32_t kPondHeight = 8;  // the pond's corners, one level under the ground
constexpr std::int32_t kSkiTopHeight =
    24;  // the top row of the ski slope; the slope falls back to the ground (12) in three steps
constexpr std::int32_t kSkiDirection[2] = {5, 3};  // walk direction of the slope of id 0 / 1 (2742, 255c)

tr::Cell step_cell(const tr::Tables& tables, tr::Cell c, int dir, int n = 1) {
    for (int i = 0; i < n; ++i) {
        c = tr::neighbour(tables, c.x, c.y, dir);
    }
    return c;
}

}  // namespace

std::vector<Command> site_commands(const ct::City& city, const BuildingChoice& b, int x, int y) {
    std::vector<Command> out;
    const tr::Tables& tables = city.net->tables;
    const tr::Cell anchor{.x = x, .y = y};
    if (b.cls == ct::BuildingClass::water_small || b.cls == ct::BuildingClass::water_large ||
        b.cls == ct::BuildingClass::port) {
        const int n = b.cls == ct::BuildingClass::water_small ? 2 : (b.cls == ct::BuildingClass::port ? 3 : 4);
        // One water cell at a time (radius 0), the rows in direction 5 and the cells in direction 3 like the tool's
        // area.
        for (int r = 0; r < n; ++r) {
            for (int k = 0; k < n; ++k) {
                const tr::Cell c = step_cell(tables, step_cell(tables, anchor, 5, r), 3, k);
                out.emplace_back(TerrainEdit{.tool = "water", .x = c.x, .y = c.y, .radius = 0, .height = kPondHeight});
            }
        }
    } else if (b.cls == ct::BuildingClass::ski && (b.id == 0 || b.id == 1)) {
        // Three rows of three cells, level across and one level lower per row (255c): the top corner of every cell.
        const int d = kSkiDirection[b.id];
        const int e = d == 3 ? 5 : 3;
        for (int r = 0; r <= 3; ++r) {
            for (int k = 0; k <= 3; ++k) {
                const tr::Cell c = step_cell(tables, step_cell(tables, anchor, d, r), e, k);
                const terrain::GridPoint top = terrain::cell_corners(c.x, c.y)[0];
                out.emplace_back(
                    TerrainEdit{.tool = "set", .x = top.x, .y = top.y, .radius = 0, .height = kSkiTopHeight - 4 * r});
            }
        }
    }
    return out;
}

std::int32_t site_level(const BuildingChoice& b) noexcept {
    return b.cls == ct::BuildingClass::ski ? kSkiTopHeight / 4 - 1 : kWaterLevel;
}

std::vector<Command> paint_commands(const Brush& b, const tr::MapLayers& map, int x, int y,
                                    std::optional<std::int32_t> level) {
    std::vector<Command> out;
    if (!tr::MapLayers::inside(x, y)) {
        return out;
    }
    const std::int32_t l = level.value_or(map.ground_level(x, y));
    switch (b.kind) {
        case Brush::Kind::stack:
            if (cell_stack(map, x, y) != b.stack) {
                out.emplace_back(SetCellStack{.x = x, .y = y, .stack = stack_to_hex(b.stack)});
            }
            if (b.crop >= 0 &&
                static_cast<unsigned>(map.mr[tr::MapLayers::index(x, y)] >> 14U) != static_cast<unsigned>(b.crop)) {
                out.emplace_back(SetCropStage{.x = x, .y = y, .stage = b.crop});
            }
            break;
        case Brush::Kind::building: {
            // Water projects stand on the water surface (DB level 3), whatever the lowered ground beneath is (#309).
            const bool on_water = b.building.cls == ct::BuildingClass::water_small ||
                                  b.building.cls == ct::BuildingClass::water_large ||
                                  b.building.cls == ct::BuildingClass::port;
            const std::int32_t view = level.value_or(on_water ? kWaterLevel : l);
            const tr::Cell at = ct::snap_cursor(x, y - 2 * view, b.building.snap);
            out.emplace_back(SimCommand{sim::cmd::BuildingPlace{.tool = b.building.tool,
                                                                .variant = b.building.variant,
                                                                .group = b.building.group,
                                                                .storeys = b.storeys,
                                                                .x = at.x,
                                                                .ys = at.y,
                                                                .view_level = view}});
            break;
        }
        case Brush::Kind::factory:
            out.emplace_back(PlaceFactory{.x = x, .y = y, .large = b.large ? 1 : 0});
            break;
        case Brush::Kind::pile:
            out.emplace_back(SetMaterialPile{.x = x, .y = y, .level = l, .units = b.units});
            break;
        case Brush::Kind::subsidiary_add:
            out.emplace_back(AddSubsidiary{.category = b.category, .x = x, .y = y});
            break;
        case Brush::Kind::subsidiary_remove:
            out.emplace_back(RemoveSubsidiary{.category = b.category, .x = x, .y = y});
            break;
        case Brush::Kind::tower: {
            const std::int32_t storeys = std::clamp(b.storeys, 1, 8);
            out.emplace_back(SetTower{.x = x,
                                      .y = y,
                                      .sprite = b.sprite,
                                      .built = storeys - 1,
                                      .target = storeys - 1,
                                      .growing = 1,
                                      .protect = 0});
            break;
        }
    }
    return out;
}

namespace detail {

Result run_catalogue(const SetCellStack& c, ct::City& city) {
    tr::MapLayers& map = city.net->map;
    const std::optional<Stack> stack = stack_from_hex(c.stack);
    if (!tr::MapLayers::inside(c.x, c.y) || !stack) {
        return refuse(
            Refusal::invalid_argument,
            std::format("set_cell_stack ({}, {}) \"{}\": outside the map or not 32 hex digits", c.x, c.y, c.stack));
    }
    // 4.2: type 0 is the void row; the editor never paints it.
    if (equal_row(map, 0, *stack) && map.cell_type(c.x, c.y) != 0) {
        return refuse(Refusal::invalid_argument,
                      std::format("set_cell_stack ({}, {}): the stack equals the void row 0", c.x, c.y));
    }
    // 4.4 format rules for a tower sprite in the stack (the tower tool keeps them too): nothing above it, and the
    // storeys of the cell's MA byte with the roof stay within level 15.
    for (std::size_t level = 0; level < stack->size(); ++level) {
        if (!is_tower_sprite((*stack)[level])) {
            continue;
        }
        for (std::size_t above = level + 1; above < stack->size(); ++above) {
            if ((*stack)[above] != tr::kNoSprite) {
                return refuse(Refusal::invalid_argument,
                              std::format("set_cell_stack ({}, {}): sprite {:#04x} at level {} above the tower sprite "
                                          "{:#04x} at level {} (F-TOWER-STACK)",
                                          c.x, c.y, (*stack)[above], above, (*stack)[level], level));
            }
        }
        const unsigned storeys = (map.ma[tr::MapLayers::index(c.x, c.y)] & 7U) + 1U;
        if (level + storeys + 1 > 15) {
            return refuse(Refusal::invalid_argument,
                          std::format("set_cell_stack ({}, {}): a tower at level {} with the cell's {} storeys would "
                                      "put the roof at level {} (F-TOWER-RANGE, max 15)",
                                      c.x, c.y, level, storeys, level + storeys));
        }
        break;
    }
    if (!set_cell_stack(map, c.x, c.y, *stack)) {
        return refuse(
            Refusal::catalogue_full,
            catalogue_full_message(map, std::format("set_cell_stack ({}, {}) {}", c.x, c.y, describe_stack(*stack))));
    }
    return {};
}

Result run_catalogue(const SetCropStage& c, ct::City& city) {
    if (!tr::MapLayers::inside(c.x, c.y) || c.stage < 0 || c.stage > 3) {
        return refuse(
            Refusal::invalid_argument,
            std::format("set_crop_stage ({}, {}) = {}: outside the map or stage outside 0..3", c.x, c.y, c.stage));
    }
    std::uint16_t& w = city.net->map.mr[tr::MapLayers::index(c.x, c.y)];
    w = static_cast<std::uint16_t>((w & 0x3FFFU) | (static_cast<unsigned>(c.stage) << 14U));
    return {};
}

Result run_catalogue(const SetMaterialPile& c, ct::City& city) {
    tr::MapLayers& map = city.net->map;
    if (!tr::MapLayers::inside(c.x, c.y) || c.level < 0 || c.level >= tr::kDrLevels || c.units < 0 || c.units > 4) {
        return refuse(Refusal::invalid_argument,
                      std::format("set_material_pile ({}, {}) L{} = {} units: outside the map, levels 0..11 or "
                                  "units 0..4",
                                  c.x, c.y, c.level, c.units));
    }
    const std::uint8_t ground = map.cell_sprite(c.x, c.y, c.level);
    if (ground != kOwnLand && ground != kFactoryYard) {
        return refuse(
            Refusal::invalid_argument,
            std::format("set_material_pile ({}, {}) L{}: piles lie only on sprite 0x01 or 0x0B (here {:#04x})", c.x,
                        c.y, c.level, ground));
    }
    const std::uint8_t now = map.track_sprite(c.x, c.y, c.level);
    if (now != tr::kNoSprite && (now < 0xFB || now > 0xFE)) {
        return refuse(Refusal::invalid_argument,
                      std::format("set_material_pile ({}, {}) L{}: the level holds track sprite {:#04x}", c.x, c.y,
                                  c.level, now));
    }
    const auto want = static_cast<std::uint8_t>(c.units == 0 ? tr::kNoSprite : kPileBase + c.units);
    if (!map.set_track_sprite(c.x, c.y, c.level, want)) {
        const CatalogueUsage u = catalogue_usage(map);
        return refuse(Refusal::catalogue_full,
                      std::format("set_material_pile ({}, {}) L{}: the track catalogue is full ({} of {} entries in "
                                  "use, DR {} rows)",
                                  c.x, c.y, c.level, u.dr_used, kDrUsable, kDrRows));
    }
    return {};
}

Result run_catalogue(const PlaceFactory& c, ct::City& city) {
    tr::MapLayers& map = city.net->map;
    if (!tr::MapLayers::inside(c.x, c.y) || c.large < 0 || c.large > 1) {
        return refuse(
            Refusal::invalid_argument,
            std::format("place_factory ({}, {}) large={}: outside the map or large not 0/1", c.x, c.y, c.large));
    }
    ct::Subsidiaries& subs = city.state.subs;
    if (subs.total() >= ct::kSubsidiaries) {
        return refuse(Refusal::table_full, std::format("place_factory ({}, {}): the subsidiary table is full ({} of "
                                                       "{} entries)",
                                                       c.x, c.y, subs.total(), ct::kSubsidiaries));
    }
    if (find_subsidiary(subs, 0, c.x, c.y) >= 0) {
        return refuse(Refusal::invalid_argument,
                      std::format("place_factory ({}, {}): the cell already has a factory entry", c.x, c.y));
    }
    const int level = map.ground_level(c.x, c.y);
    Stack stack = cell_stack(map, c.x, c.y);
    stack[static_cast<std::size_t>(level)] = c.large != 0 ? 0x3B : 0x38;
    if (!set_cell_stack(map, c.x, c.y, stack)) {
        return refuse(Refusal::catalogue_full,
                      catalogue_full_message(map, std::format("place_factory ({}, {})", c.x, c.y)));
    }
    const int at = subs.alloc(0, static_cast<std::uint8_t>(c.x), static_cast<std::uint8_t>(c.y));
    if (at >= 0) {
        subs.counter[static_cast<std::size_t>(at)] = 0;
        subs.last[static_cast<std::size_t>(at)] = 0;
    }
    return {};
}

Result run_catalogue(const AddSubsidiary& c, ct::City& city) {
    if (!tr::MapLayers::inside(c.x, c.y) || c.category < 0 || c.category >= static_cast<int>(ct::kCategories)) {
        return refuse(Refusal::invalid_argument,
                      std::format("add_subsidiary {} at ({}, {}): outside the map or category outside 0..20",
                                  c.category, c.x, c.y));
    }
    ct::Subsidiaries& subs = city.state.subs;
    const auto cat = static_cast<unsigned>(c.category);
    if (find_subsidiary(subs, cat, c.x, c.y) >= 0) {
        return refuse(Refusal::invalid_argument, std::format("add_subsidiary {} at ({}, {}): the cell already has an "
                                                             "entry of this category",
                                                             c.category, c.x, c.y));
    }
    const int at = subs.alloc(cat, static_cast<std::uint8_t>(c.x), static_cast<std::uint8_t>(c.y));
    if (at < 0) {
        return refuse(Refusal::table_full, std::format("add_subsidiary {} at ({}, {}): the subsidiary table is full "
                                                       "({} of {} entries)",
                                                       c.category, c.x, c.y, subs.total(), ct::kSubsidiaries));
    }
    subs.counter[static_cast<std::size_t>(at)] = 0;
    subs.last[static_cast<std::size_t>(at)] = 0;
    return {};
}

Result run_catalogue(const RemoveSubsidiary& c, ct::City& city) {
    if (c.category < 0 || c.category >= static_cast<int>(ct::kCategories)) {
        return refuse(Refusal::invalid_argument,
                      std::format("remove_subsidiary {} at ({}, {}): category outside 0..20", c.category, c.x, c.y));
    }
    ct::Subsidiaries& subs = city.state.subs;
    const auto cat = static_cast<unsigned>(c.category);
    const int k = find_subsidiary(subs, cat, c.x, c.y);
    if (k < 0 || !subs.remove(cat, static_cast<unsigned>(k), city.net->map)) {
        return refuse(Refusal::invalid_argument,
                      std::format("remove_subsidiary {} at ({}, {}): no such entry", c.category, c.x, c.y));
    }
    return {};
}

}  // namespace detail

}  // namespace oa4::editor
