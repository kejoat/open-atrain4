// Building tools 10-18, airport 22, port 23 (windows 40-48, 52, 53; ui.md 16.2, transport.md 3.8.5). Package G2c.
//
// The cursor cell shows the footprint of the building (outline) and its price (build + land, "-" for a refused
// cell); a click builds or - in remove mode - removes the building through the sim commands building_place /
// building_remove, refusals show the original's message. Variant icons (ids 1002...), the office tool's five storey
// rows and its MITTEL / HOCH / GROSS group buttons (ids 0x3F4...0x3F6) keep their state for the run like the
// original's DGROUP words (DS:0x103C + 2k, 0x0FDC, 0x0FE2). With the Optionen extra "build over" on and Shift held,
// a build click and the price preview use building_replace (transport.md 3.8.5g): the price is the total of the
// building, the bought and removed buildings and the land, also when the cash cannot pay it; pressing or releasing
// Shift updates the cursor cell at once (#78).
#include "building_tools.hpp"

#include <algorithm>
#include <array>
#include <span>
#include <string>
#include <vector>

#include "../windows/factories.hpp"
#include "oa4/core/log.hpp"
#include "oa4/sim/city/buildings.hpp"
#include "oa4/sim/city/tables.hpp"
#include "oa4/ui/desktop.hpp"
#include "oa4/ui/number_print.hpp"
#include "oa4/ui/tile_picture.hpp"
#include "oa4/world/game_tables.hpp"

namespace oa4::app::tools {

void BuildToolWindow::locate_price_box(WindowContext& ctx) {
    if (price_y_ >= 0) {
        return;
    }
    const formats::A4Fmt* fmt = ctx.desktop().resources().fmt;
    if (fmt == nullptr) {
        return;
    }
    try {
        for (const formats::FmtRecord& r : fmt->window(static_cast<std::uint32_t>(fmt_id_)).records) {
            if (r.type == 'D' && r.text.empty() && r.numbers.size() >= 2) {
                price_y_ = r.numbers[1];
                set_price_box_y(price_y_);
                return;
            }
        }
    } catch (const std::exception& e) {
        OA4_LOG_ERROR("app", "tool {}: window {} has no readable records ({})", tool(), fmt_id_, e.what());
    }
    OA4_LOG_WARN("app", "tool {}: window {} has no price box", tool(), fmt_id_);
}

void BuildToolWindow::show_price_or_dash(WindowContext& ctx, std::optional<std::int32_t> price) {
    if (price) {
        show_price(ctx, *price, 11);
        return;
    }
    const formats::BitmapFont* font = ctx.desktop().resources().fonts.asc16l;
    if (font == nullptr || price_y_ < 0) {
        return;
    }
    const ui::CursorPause pause(ctx.desktop());
    // 11 cells of the number field: blank, the last one a dash (454e:22f8 area, hypothesis for the glyph).
    for (std::int32_t i = 0; i < 11; ++i) {
        ctx.desktop().canvas().glyph_inverse(*font, static_cast<std::uint8_t>(i == 0 ? '-' : ' '),
                                             kPriceLastCell + dx() - 8 * i, kToolWindowAt.y + price_y_ + cell_dy_,
                                             ui::kNumberBoxBackground, 14, ui::kNumberBoxForeground);
    }
}

namespace {

namespace ct = sim::city;

constexpr std::uint16_t kFirstIcon = 1002;  // 0x3EA: the first icon / storey row picture
constexpr std::uint16_t kStoreyButton = 1007;
constexpr std::uint16_t kGroupButton = 0x3F4;
constexpr std::int32_t kTowerTool = 18;
constexpr std::int32_t kTowerRows = 5;
constexpr std::int32_t kStoreysDs = 0x0EB2;  // storeys word per building id (DS:0x0FE2 + 2 (5 G + V) for tool 18)

// Variant counts of tools 10..17 (the price-word counts DS:0x3DC4[k], transport.md 3.8.5a); 18: five rows.
int variant_count(int tool) noexcept {
    static constexpr std::array<int, 8> kCounts{2, 4, 9, 6, 5, 8, 3, 9};
    if (tool >= 10 && tool <= 17) {
        return kCounts[static_cast<std::size_t>(tool - 10)];
    }
    return tool == kTowerTool ? kTowerRows : 0;
}

// DS:0x103C + 2k: the selected variant of tools 10..19, kept for the run.
std::int32_t& variant_of(int tool) noexcept {
    static std::array<std::int32_t, 10> variants{};
    return variants[static_cast<std::size_t>(std::clamp(tool - 10, 0, 9))];
}
// DS:0x0FDC: the tower group (MITTEL 0, HOCH 1, GROSS 2).
std::int32_t& tower_group() noexcept {
    static std::int32_t group = 0;
    return group;
}
// DS:0x0FE2 + 2 i: the storeys word of the 3 x 5 towers; 0 = not read from the tables yet.
std::int32_t& storeys_word(int index) noexcept {
    static std::array<std::int32_t, 15> words{};
    return words[static_cast<std::size_t>(std::clamp(index, 0, 14))];
}

std::pair<int, int> footprint_nibbles(const ct::City& city, int id) {
    const std::uint8_t b = city.tables.u8(ct::kDsFootprints + static_cast<std::uint32_t>(id - 0xA8));
    const auto side = [](int v) { return v == 15 ? 16 : v; };
    return {side(b & 0x0F), side(b >> 4)};
}

// The cells a building of this kind covers around the cursor cell (16.3, 3.8.5a): rows start one direction-5 step
// apart and run in direction 3; a ski slope is the four cells 3-5-7 / 5-3-1; water projects 2 x 2, 4 x 4, 3 x 3.
std::vector<ScreenCell> footprint_cells(const ct::City* city, int tool, int variant, int group, ScreenCell at) {
    std::vector<ScreenCell> cells;
    int rows = 1;
    int per_row = 1;
    if (city != nullptr) {
        const ct::BuildingKind kind = ct::building_kind(*city, tool, variant, group);
        switch (kind.cls) {
            case ct::BuildingClass::footprint:
            case ct::BuildingClass::pieces:
                if (kind.id >= 0xA8) {
                    std::tie(rows, per_row) = footprint_nibbles(*city, kind.id);
                }
                break;
            case ct::BuildingClass::ski: {
                const std::array<int, 3> dirs =
                    kind.id == 0 ? std::array<int, 3>{3, 5, 7} : std::array<int, 3>{5, 3, 1};
                ScreenCell c = at;
                cells.push_back(c);
                for (const int d : dirs) {
                    c = step(c, d);
                    cells.push_back(c);
                }
                return cells;
            }
            case ct::BuildingClass::water_small:
                rows = per_row = 2;
                break;
            case ct::BuildingClass::water_large:
                rows = per_row = 4;
                break;
            case ct::BuildingClass::port:
                rows = per_row = 3;
                break;
            default:
                break;
        }
    }
    for (int r = 0; r < rows; ++r) {
        const ScreenCell start = step(at, 5, r);
        for (int c = 0; c < per_row; ++c) {
            cells.push_back(step(start, 3, c));
        }
    }
    return cells;
}

class BuildingToolWindow final : public BuildToolWindow {
public:
    explicit BuildingToolWindow(const WindowEntry& entry) : BuildToolWindow(entry) {}

protected:
    [[nodiscard]] bool placeable() const noexcept override { return true; }

    // #115: R / Shift+R step through the tool's variants (the icons; the office tower's rows).
    bool cycle_variant(WindowContext& ctx, int dir) override {
        const int count = variant_count(tool());
        if (count <= 1) {
            return false;
        }
        variant_of(tool()) = (variant_of(tool()) + dir + count) % count;
        OA4_LOG_DEBUG("app", "building tool {}: variant {} by key", tool(), variant_of(tool()));
        draw_state(ctx);
        on_cursor(ctx, cursor_cell());
        return true;
    }

    void draw_state(WindowContext& ctx) override {
        locate_price_box(ctx);
        // Hook 1822:0d9a (2282:1618, 2282:166e): mode buttons, the variant icon / storey rows, the group buttons.
        mark_buttons(ctx, mode_button(), 0, 1);
        const int count = variant_count(tool());
        if (tool() == kTowerTool) {
            if (rows_group_ != tower_group()) {  // 2282:361e: only when the group changed (DS:0x382E)
                draw_row_pictures(ctx);
                rows_group_ = tower_group();
            }
            mark_buttons(ctx, static_cast<std::uint16_t>(kGroupButton + tower_group()), 12, 14);
            mark_buttons(ctx, static_cast<std::uint16_t>(kFirstIcon + variant_of(tool())), 2, 6);
            draw_storeys(ctx);
        } else if (count > 0) {
            mark_buttons(ctx, static_cast<std::uint16_t>(kFirstIcon + variant_of(tool())), 2,
                         static_cast<std::size_t>(count + 1));
        }
        show_price_or_dash(ctx, std::nullopt);
    }

    void on_button(WindowContext& ctx, std::uint16_t id) override {
        const int count = variant_count(tool());
        if (tool() == kTowerTool) {
            if (id >= kGroupButton && id < kGroupButton + 3) {
                tower_group() = id - kGroupButton;
            } else if (id >= kFirstIcon && id < kFirstIcon + kTowerRows) {
                variant_of(tool()) = id - kFirstIcon;
            } else if (id >= kStoreyButton && id < kStoreyButton + kTowerRows) {
                // Hypothesis: a click on the figure beside the picture selects the row and steps its storeys
                // (4 at a time on screen, one word) up to the tower's limit, then back to 1.
                const int row = id - kStoreyButton;
                variant_of(tool()) = row;
                step_storeys(ctx, row);
            } else {
                OA4_LOG_TRACE("app", "tool {}: button {:#x} ignored", tool(), id);
                return;
            }
        } else if (id >= kFirstIcon && id < kFirstIcon + count) {
            variant_of(tool()) = id - kFirstIcon;
        } else {
            OA4_LOG_TRACE("app", "tool {}: button {:#x} ignored", tool(), id);
            return;
        }
        OA4_LOG_DEBUG("app", "building tool {}: variant {} group {}", tool(), variant_of(tool()), tower_group());
        draw_state(ctx);
        on_cursor(ctx, cursor_cell());
    }

    void on_mode(WindowContext& ctx) override { on_cursor(ctx, cursor_cell()); }
    [[nodiscard]] bool ctrl_removes() const noexcept override { return true; }
    [[nodiscard]] bool supports_build_over() const noexcept override { return true; }

    // Window 48's hook first resets DS:0x382E, so a fresh window gets its row pictures.
    void on_window_drawn(WindowContext& /*ctx*/) override { rows_group_ = -1; }

    void on_press(WindowContext& ctx, ScreenCell cell) override {
        build(ctx, removal_or_command(ctx, cell));
        on_cursor(ctx, cursor_cell());
    }

    void on_cursor(WindowContext& ctx, std::optional<ScreenCell> cell) override {
        if (!cell) {
            hide_outline(ctx);
            show_price_or_dash(ctx, std::nullopt);
            return;
        }
        const ScreenCell raw = *cell;
        cell = snapped(ctx, *cell);
        std::vector<ScreenCell> cells = footprint_cells(ctx.city_model(), tool(), variant(), group(), *cell);
        sim::cmd::Command cmd = command(ctx, *cell);
        if (const auto plan = category_removal(ctx, raw)) {
            // Modern (#323): the object under the cursor, whatever variant is selected
            cells = plan_cells(*plan);
            cmd = *plan->command;
        }
        show_outline(ctx, cells);
        const sim::cmd::Result r = ctx.check(cmd);
        // A refusal shows "-". The original prices every cell that passes the validation (2282:17a6), also when the
        // click would stop at the cash, the catalogue or the materials (capture tools/19: 3,612,000 at (98, 85)); the
        // build-over extra shows its total there too, the buy-out is the figure the player needs to see (#78).
        const bool priced = r.ok() || r.reason == sim::cmd::Reason::cannot_afford ||
                            r.reason == sim::cmd::Reason::no_materials || r.reason == sim::cmd::Reason::catalogue_full;
        show_price_or_dash(ctx, priced ? std::optional<std::int32_t>{r.amount} : std::nullopt);
        show_ghost(ctx, cmd, remove_mode(), cells);
    }

private:
    std::int32_t rows_group_ = -1;  // group whose row pictures are on screen

    // 2282:361e: the five storey-row pictures of the group, built-in pictures k = 60 + 5 G + row (ui.md 2.10) in the
    // row boxes of DS:0x3E78 with the shifts of DS:0x3EA0, window at (16, 16).
    void draw_row_pictures(WindowContext& ctx) const {
        ui::TilePictures* pictures = ctx.desktop().resources().tile_pictures;
        const world::GameTables* tables = ctx.game_tables();
        if (pictures == nullptr || tables == nullptr || tables->picture_windows.empty()) {
            OA4_LOG_DEBUG("app", "office tool: no sprites or tables; row pictures not drawn");
            return;
        }
        static constexpr std::array<char, 15> kRowKeys{};  // cache keys of the 15 built-in pictures
        const std::span<const world::DgroupWindow> win = tables->picture_windows;
        const auto word = [&](std::uint32_t ds) {
            return static_cast<std::int32_t>(world::dgroup_i16(win, ds).value_or(0));
        };
        const ui::CursorPause pause(ctx.desktop());
        for (int row = 0; row < kTowerRows; ++row) {
            const auto box_ds = static_cast<std::uint32_t>(0x3E78 + 8 * row);
            const int entry = 5 * tower_group() + row;
            const auto shift_ds = static_cast<std::uint32_t>(0x3EA0 + 4 * entry);
            const std::array<std::uint16_t, ui::kPictureCells> cells =
                ui::builtin_picture_cells(60 + entry, [&](std::size_t i) {
                    return world::dgroup_u8(win, 0x0215 + static_cast<std::uint32_t>(i)).value_or(0);
                });
            const render::Rect box{origin().x + word(box_ds), origin().y + word(box_ds + 2), word(box_ds + 4),
                                   word(box_ds + 6)};
            pictures->draw(ctx.desktop().canvas(), &kRowKeys.at(static_cast<std::size_t>(entry)),
                           ui::kGridPictureBase + 60 + entry, word(shift_ds), word(shift_ds + 2), cells, box);
        }
    }

    // The original's cursor cell (1e54:0818): multi-cell buildings drawn piece by map position move in steps of their
    // size, so the ghost and the building always show the whole picture (#118, #139). With the Modern switch
    // tweak.free_building_placement (#195) they stay on the mouse cell, and the remove mode moves to the anchor of the
    // building under the cursor (sim::city::tool_cursor).
    [[nodiscard]] ScreenCell snapped(WindowContext& ctx, ScreenCell cell) const {
        const ct::City* city = ctx.city_model();
        if (city == nullptr) {
            return cell;
        }
        const sim::transport::Cell c =
            ct::tool_cursor(*city, tool(), variant(), remove_mode(), cell.x, cell.ys, view_level(ctx));
        return {.x = c.x, .ys = c.y};
    }

    // The click's command at the mouse cell `raw`: in Modern's remove mode the own object of this menu under it,
    // whatever variant is selected (#323); else the selected variant's command at the snapped cell.
    [[nodiscard]] sim::cmd::Command removal_or_command(WindowContext& ctx, ScreenCell raw) const {
        if (const auto plan = category_removal(ctx, raw)) {
            return *plan->command;
        }
        return command(ctx, snapped(ctx, raw));
    }

    [[nodiscard]] std::int32_t variant() const noexcept { return variant_count(tool()) > 0 ? variant_of(tool()) : 0; }
    [[nodiscard]] std::int32_t group() const noexcept { return tool() == kTowerTool ? tower_group() : 0; }

    // The storeys word of a tower row; first use reads the table value (3.8.5c).
    std::int32_t storeys(WindowContext& ctx, int row) const {
        std::int32_t& w = storeys_word(5 * tower_group() + row);
        if (w == 0) {
            const ct::City* city = ctx.city_model();
            const auto ds = static_cast<std::uint32_t>(kStoreysDs + 2 * (0x98 + 5 * tower_group() + row));
            w = city != nullptr ? city->tables.u16(ds) : 1;
            w = std::max(w, 1);
        }
        return w;
    }
    [[nodiscard]] std::int32_t limit(WindowContext& ctx, int row) const {
        const ct::City* city = ctx.city_model();
        return city != nullptr
                   ? city->tables.u8(ct::kDsTowers + 9 * static_cast<std::uint32_t>(2 + 5 * tower_group() + row))
                   : 0;
    }
    void step_storeys(WindowContext& ctx, int row) {
        const std::int32_t lim = limit(ctx, row);
        if (lim <= 0) {
            return;
        }
        std::int32_t& w = storeys_word(5 * tower_group() + row);
        w = storeys(ctx, row) % lim + 1;
    }

    // 2282:166e: per row the storeys (word x 4) at y 0x77 + 0x2F i and the limit (byte x 4) at y 0x89 + 0x2F i, each by
    // 28ad:066e with the suffix '`' (an empty ASC16L glyph) in the cell at x 0x70 and the number in two cells left of
    // it (number_print mode 1: ASC16L, 14 rows, black 0xBB on the cell colour 0x0B, blank cells up to the width). The
    // rule between the two numbers belongs to the window's records and stays.
    void draw_storeys(WindowContext& ctx) {
        const formats::BitmapFont* font = ctx.desktop().resources().fonts.asc16l;
        if (font == nullptr) {
            return;
        }
        const ui::CursorPause pause(ctx.desktop());
        ui::Canvas& canvas = ctx.desktop().canvas();
        const auto field = [&](std::int32_t value, std::int32_t y) {
            const std::string cells = ui::number_cells(value, 2, ui::number_format::count);
            canvas.glyph_inverse(*font, '`', 0x70 + dx(), y, ui::colour::grey, 14, ui::colour::black);
            for (std::int32_t i = 0; i < std::max<std::int32_t>(2, static_cast<std::int32_t>(cells.size())); ++i) {
                const auto at = static_cast<std::size_t>(i);
                const char ch = at < cells.size() ? cells[cells.size() - 1 - at] : ' ';
                canvas.glyph_inverse(*font, static_cast<std::uint8_t>(ch), 0x68 + dx() - 8 * i, y, ui::colour::grey, 14,
                                     ui::colour::black);
            }
        };
        for (int row = 0; row < kTowerRows; ++row) {
            field(4 * storeys(ctx, row), 0x77 + 0x2F * row);
            field(4 * limit(ctx, row), 0x89 + 0x2F * row);
        }
    }

    [[nodiscard]] sim::cmd::Command command(WindowContext& ctx, ScreenCell cell) const {
        const std::int32_t level = view_level(ctx);
        if (remove_mode()) {
            return sim::cmd::BuildingRemove{.tool = tool(),
                                            .variant = variant(),
                                            .group = group(),
                                            .x = cell.x,
                                            .ys = cell.ys,
                                            .view_level = level};
        }
        const std::int32_t floors = tool() == kTowerTool ? storeys(ctx, variant_of(tool())) : 0;
        if (ctx.reserve_held()) {  // remake extra (transport.md 3.8.5i): a reservation instead of the building
            return sim::cmd::BuildingReserve{.tool = tool(),
                                             .variant = variant(),
                                             .group = group(),
                                             .storeys = floors,
                                             .x = cell.x,
                                             .ys = cell.ys,
                                             .view_level = level};
        }
        if (ctx.build_over_held()) {  // remake extra (transport.md 3.8.5g): may replace buildings of others
            return sim::cmd::BuildingReplace{.tool = tool(),
                                             .variant = variant(),
                                             .group = group(),
                                             .storeys = floors,
                                             .x = cell.x,
                                             .ys = cell.ys,
                                             .view_level = level};
        }
        return sim::cmd::BuildingPlace{.tool = tool(),
                                       .variant = variant(),
                                       .group = group(),
                                       .storeys = floors,
                                       .x = cell.x,
                                       .ys = cell.ys,
                                       .view_level = level};
    }
};

}  // namespace

void reset_building_tool_memory() noexcept {
    for (int tool = 10; tool <= 19; ++tool) {
        variant_of(tool) = 0;
    }
    tower_group() = 0;
    for (int i = 0; i < 15; ++i) {
        storeys_word(i) = 0;
    }
}

void set_building_choices(const GameSession::ToolChoices& choices) noexcept {
    for (int tool = 10; tool <= 19; ++tool) {
        variant_of(tool) = choices.variants[static_cast<std::size_t>(tool - 10)];
    }
    tower_group() = choices.tower_group;
    OA4_LOG_DEBUG("app", "building tools start on variants {} {} {} {} {} {} {} {} {} {}, office group {}",
                  choices.variants[0], choices.variants[1], choices.variants[2], choices.variants[3],
                  choices.variants[4], choices.variants[5], choices.variants[6], choices.variants[7],
                  choices.variants[8], choices.variants[9], choices.tower_group);
}

GameSession::ToolChoices building_choices() noexcept {
    GameSession::ToolChoices c;
    for (int tool = 10; tool <= 19; ++tool) {
        c.variants[static_cast<std::size_t>(tool - 10)] = variant_of(tool);
    }
    c.tower_group = tower_group();
    return c;
}

}  // namespace oa4::app::tools

namespace oa4::app::factory {

std::unique_ptr<GameWindow> building_tools(const WindowEntry& entry) {
    switch (entry.event) {
        case 0x113:  // land tool (19)
            return tools::make_land_tool(entry);
        case 0x11B:  // the remake's demolish tool (27, #81)
            return tools::make_demolish_tool(entry);
        case 0x10A:  // factory
        case 0x10B:
        case 0x10C:
        case 0x10D:
        case 0x10E:
        case 0x10F:
        case 0x110:
        case 0x111:
        case 0x112:  // office
        case 0x116:  // airport
        case 0x117:  // port
            return std::make_unique<tools::BuildingToolWindow>(entry);
        default:
            return factory::tool_session(entry);
    }
}

}  // namespace oa4::app::factory
