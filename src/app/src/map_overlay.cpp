// Modern map overlays (oa4/app/map_overlay.hpp, issue #261).
#include "oa4/app/map_overlay.hpp"

#include <algorithm>
#include <climits>
#include <cstdlib>

#include "oa4/core/log.hpp"
#include "oa4/sim/city/land.hpp"
#include "oa4/sim/city/state.hpp"
#include "oa4/sim/transport/movement.hpp"
#include "oa4/ui/fmt_window.hpp"

namespace oa4::app {
namespace {

constexpr int kBlocks = 16;  // 16 x 16 blocks of 8 x 8 cells
constexpr int kBlockSide = 8;
constexpr unsigned kPileFirst = 0xFB;  // DR piece 0xFB..0xFE = 1..4 units (city-and-market.md 1.8)
constexpr unsigned kPileLast = 0xFE;
constexpr std::uint32_t kPileMax = 8;  // units per cell for the top band

std::size_t cell_index(int x, int y) noexcept {
    return static_cast<std::size_t>(y) * 128U + static_cast<std::size_t>(x);
}

std::size_t block_of(int x, int y) noexcept {
    return static_cast<std::size_t>((y / kBlockSide) * kBlocks + x / kBlockSide);
}

void fill_block(render::OverlayGrid& grid, std::size_t block, std::uint8_t level) {
    const int bx = static_cast<int>(block) % kBlocks;
    const int by = static_cast<int>(block) / kBlocks;
    for (int y = by * kBlockSide; y < (by + 1) * kBlockSide; ++y) {
        for (int x = bx * kBlockSide; x < (bx + 1) * kBlockSide; ++x) {
            grid.level[cell_index(x, y)] = level;
        }
    }
}

void reset(render::OverlayGrid& grid, render::OverlayKind kind) {
    grid.kind = kind;
    grid.level.fill(0);
}

struct Texts {
    std::string_view de;
    std::string_view en;
    [[nodiscard]] std::string_view in(Language l) const noexcept { return l == Language::de ? de : en; }
};

struct Names {
    Texts name;
    Texts short_name;  // at most 5 characters (the panel button)
};
constexpr std::array<Names, render::kOverlayKindCount> kNames{{
    {{"AUS", "OFF"}, {"AUS", "OFF"}},
    {{"BODENWERT", "LAND VALUE"}, {"WERT", "LAND"}},
    {{"BEVÖLKERUNGSDICHTE", "POPULATION DENSITY"}, {"DICHT", "DENS"}},
    {{"FAHRGASTNACHFRAGE", "PASSENGER DEMAND"}, {"NACHF", "DEM"}},
    {{"EINZUGSGEBIET", "CATCHMENT"}, {"EINZG", "AREA"}},
    {{"MATERIAL", "MATERIAL"}, {"MATER", "MATL"}},
}};
constexpr std::array<std::string_view, render::kOverlayKindCount> kIds{"none",   "land_value", "population",
                                                                       "demand", "catchment",  "material"};

std::size_t kind_index(render::OverlayKind kind) noexcept {
    return std::min(static_cast<std::size_t>(kind), render::kOverlayKindCount - 1);
}

std::int32_t text_px(std::string_view game_text) noexcept {  // ASC08S: advance 6, space 3
    std::int32_t w = 0;
    for (const char c : game_text) {
        w += c == ' ' ? 3 : 6;
    }
    return w;
}

std::uint8_t nearest_entry_impl(const formats::Palette& palette, formats::Rgb c) noexcept {
    std::uint8_t best = 0;
    std::int32_t best_d = INT32_MAX;
    for (std::size_t i = 0; i < formats::Palette::kColors; ++i) {
        const formats::Rgb p = palette.colors[i];
        const std::int32_t dr = p.r - c.r;
        const std::int32_t dg = p.g - c.g;
        const std::int32_t db = p.b - c.b;
        const std::int32_t d = dr * dr + dg * dg + db * db;
        if (d < best_d) {
            best_d = d;
            best = static_cast<std::uint8_t>(i);
        }
    }
    return best;
}

}  // namespace

std::uint8_t nearest_palette_entry(const formats::Palette& palette, formats::Rgb c) noexcept {
    return nearest_entry_impl(palette, c);
}

render::OverlayKind next_overlay(render::OverlayKind kind) noexcept {
    const auto next = (static_cast<std::size_t>(kind) + 1) % render::kOverlayKindCount;
    return static_cast<render::OverlayKind>(next);
}

std::string_view overlay_id(render::OverlayKind kind) noexcept {
    return kIds[kind_index(kind)];
}

std::string_view overlay_name(render::OverlayKind kind, Language language) noexcept {
    return kNames[kind_index(kind)].name.in(language);
}

std::string_view overlay_short_name(render::OverlayKind kind, Language language) noexcept {
    return kNames[kind_index(kind)].short_name.in(language);
}

OverlayLegend overlay_legend(render::OverlayKind kind, Language language, bool picked) {
    const auto pick = [language](std::string_view de, std::string_view en) {
        return std::string{language == Language::de ? de : en};
    };
    OverlayLegend l;
    l.title = std::string{overlay_name(kind, language)};
    switch (kind) {
        case render::OverlayKind::land_value:
            l.note = pick("PREISKLASSE PRO FELD, RELATIV", "PRICE CLASS PER CELL, RELATIVE");
            l.low = pick("NIEDRIG", "LOW");
            l.high = pick("HOCH", "HIGH");
            break;
        case render::OverlayKind::population:
            l.note = pick("PRO 8X8-BLOCK, RELATIV", "PER 8X8 BLOCK, RELATIVE");
            l.low = pick("WENIG", "FEW");
            l.high = pick("VIELE", "MANY");
            break;
        case render::OverlayKind::demand:
            l.note = pick("JETZT, PRO 8X8-BLOCK", "NOW, PER 8X8 BLOCK");
            l.low = pick("WENIG", "LOW");
            l.high = pick("SPITZE", "PEAK");
            break;
        case render::OverlayKind::catchment:
            l.note = picked ? pick("STATION UNTER DER MAUS", "STATION UNDER THE MOUSE")
                            : pick("ALLE STATIONEN", "ALL STATIONS");
            if (picked) {  // the freight reach is drawn for a chosen station only
                l.items.emplace_back(3, pick("GÜTER, RADIUS 18", "FREIGHT, RADIUS 18"));
            }
            l.items.emplace_back(5, pick("FAHRGÄSTE, BLOCK", "PASSENGERS, BLOCK"));
            l.items.emplace_back(6, pick("STATION", "STATION"));
            break;
        case render::OverlayKind::material:
            l.note = pick("HALDEN UND QUELLEN", "PILES AND SOURCES");
            l.low = pick("WENIG", "FEW");
            l.high = pick("VIEL", "MANY");
            l.items = {{6, pick("FABRIK", "FACTORY")}};
            break;
        case render::OverlayKind::none:
            break;
    }
    return l;
}

void compute_land_value(const tr::Network& net, render::OverlayGrid& grid) {
    reset(grid, render::OverlayKind::land_value);
    std::array<std::uint8_t, render::kOverlayCells> cls{};
    std::uint32_t peak = 0;
    for (int y = 0; y < 128; ++y) {
        for (int x = 0; x < 128; ++x) {
            const auto c = static_cast<std::uint8_t>(std::clamp(sim::city::price_class(net, x, y), 0, 15));
            cls[cell_index(x, y)] = c;
            peak = std::max<std::uint32_t>(peak, c);
        }
    }
    for (std::size_t i = 0; i < cls.size(); ++i) {
        grid.level[i] = render::overlay_band(cls[i], peak);
    }
}

void compute_population(const tr::Network& net, render::OverlayGrid& grid) {
    reset(grid, render::OverlayKind::population);
    std::array<std::uint32_t, 256> pop{};
    std::uint32_t peak = 0;
    for (std::size_t b = 0; b < pop.size(); ++b) {
        const int c0 = net.city.a[b] & 15;
        const int c1 = net.city.a[b] >> 4;
        const int c2 = net.city.b[b] & 15;
        const int c3 = net.city.b[b] >> 4;
        pop[b] = static_cast<std::uint32_t>(((c1 + c2 + c3) / 2 + c0) / 2);
        peak = std::max(peak, pop[b]);
    }
    for (std::size_t b = 0; b < pop.size(); ++b) {
        fill_block(grid, b, render::overlay_band(pop[b], peak));
    }
}

void compute_demand(const tr::Network& net, const sim::GameState& state, render::OverlayGrid& grid) {
    reset(grid, render::OverlayKind::demand);
    std::array<int, 256> d{};
    int peak = 0;
    for (int b = 0; b < kBlocks * kBlocks; ++b) {
        const int x = (b % kBlocks) * kBlockSide;
        const int y = (b / kBlocks) * kBlockSide;
        d[static_cast<std::size_t>(b)] = std::max<int>(tr::demand_fine(net, state, x, y), 0);
        peak = std::max(peak, d[static_cast<std::size_t>(b)]);
    }
    OA4_LOG_DEBUG("app", "demand overlay: hour={} day_type={} economy={} peak={}", state.hour, state.day_type,
                  state.economy_index, peak);
    for (std::size_t b = 0; b < d.size(); ++b) {
        fill_block(grid, b, render::overlay_band(static_cast<std::uint32_t>(d[b]), static_cast<std::uint32_t>(peak)));
    }
}

void mark_block(render::OverlayGrid& grid, int x, int y, std::uint8_t level) {
    if (x < 0 || y < 0 || x > 127 || y > 127) {
        return;
    }
    const std::size_t b = block_of(x, y);
    const int bx = static_cast<int>(b) % kBlocks;
    const int by = static_cast<int>(b) / kBlocks;
    for (int cy = by * kBlockSide; cy < (by + 1) * kBlockSide; ++cy) {
        for (int cx = bx * kBlockSide; cx < (bx + 1) * kBlockSide; ++cx) {
            std::uint8_t& l = grid.level[cell_index(cx, cy)];
            l = std::max<std::uint8_t>(l, level);
        }
    }
}

// The longest train's half length m = (n - 1) / 2: the stop test looks at the middle car, the demand at the head.
int longest_half_train(const tr::Network& net) {
    int m = 0;
    for (unsigned s = 0; s < net.vehicles.size(); ++s) {
        const tr::Vehicle& v = net.vehicles[s];
        if (v.on_map() && !tr::is_bus_slot(s) && (v.flags & tr::kFlagFreight) == 0) {
            m = std::max(m, static_cast<int>((v.n() - 1) / 2));
        }
    }
    return m;
}

void compute_catchment(const tr::Network& net, std::optional<StationRef> station, render::OverlayGrid& grid) {
    reset(grid, render::OverlayKind::catchment);
    const int half = longest_half_train(net);
    const auto one = [&](bool bus, std::size_t i) {
        const tr::StopTable& t = bus ? net.bus_stops : net.stations;
        if (i >= t.count() || !t.active(i)) {
            return;
        }
        const int x = t.x(i);
        const int y = t.y(i);
        const int dir = t.orientation(i);
        const tr::Cell first = tr::neighbour(net.tables, x, y, dir);  // the first stopping cell (4.6)
        if (!bus && station) {  // the freight reach: a spiral from that cell (5.3, 4.6 freight exchange)
            for (int cy = std::max(first.y - kCatchmentRadius, 0); cy <= std::min(first.y + kCatchmentRadius, 127);
                 ++cy) {
                for (int cx = std::max(first.x - kCatchmentRadius, 0); cx <= std::min(first.x + kCatchmentRadius, 127);
                     ++cx) {
                    std::uint8_t& l = grid.level[cell_index(cx, cy)];
                    l = std::max<std::uint8_t>(l, 3);
                }
            }
        }
        // Passengers: demand() reads the block of the HEAD car at the stop (4.6, 5.1). A bus stops with its head on the
        // stop cell; a train stops with its middle car on a platform cell, so the head is up to half a train away
        // along the axis, in either direction.
        if (bus) {
            mark_block(grid, first.x, first.y, 5);
        } else {
            bool any = false;
            tr::Cell c{x, y};
            for (int j = 0; j < 7; ++j) {
                c = tr::neighbour(net.tables, c.x, c.y, dir);
                const auto ju = static_cast<unsigned>(j);
                const unsigned byte = t.byte(i, tr::kStationTrack + ju / 4);
                const unsigned field =
                    net.rules.fix.station_track_field ? (byte >> (2 * (ju % 4))) & 3U : byte >> (ju % 4);
                if (field == 0) {
                    break;
                }
                if (field == 3) {
                    continue;
                }
                any = true;
                for (const int d : {dir, (dir + 4) & 7}) {
                    tr::Cell h = c;
                    for (int k = 0; k <= half; ++k) {
                        mark_block(grid, h.x, h.y, 5);
                        h = tr::neighbour(net.tables, h.x, h.y, d);
                    }
                }
            }
            if (!any) {
                mark_block(grid, first.x, first.y, 5);
            }
        }
        grid.level[cell_index(std::min(x, 127), std::min(y, 127))] = render::kOverlayMarker;
    };
    if (station) {
        one(station->bus, station->index);
        return;
    }
    for (std::size_t i = 0; i < net.stations.count(); ++i) {
        one(false, i);
    }
    for (std::size_t i = 0; i < net.bus_stops.count(); ++i) {
        one(true, i);
    }
}

void compute_material(const tr::Network& net, const sim::city::City* city, render::OverlayGrid& grid) {
    reset(grid, render::OverlayKind::material);
    for (int y = 0; y < 128; ++y) {
        for (int x = 0; x < 128; ++x) {
            std::uint32_t units = 0;
            for (int level = 0; level < tr::kDrLevels; ++level) {
                const unsigned s = net.map.track_sprite(x, y, level);
                if (s >= kPileFirst && s <= kPileLast) {
                    units += s - (kPileFirst - 1);
                }
            }
            grid.level[cell_index(x, y)] = render::overlay_band(units, kPileMax);
        }
    }
    if (city != nullptr) {  // category 0 = factories, the first entries of the subsidiary table
        const sim::city::Subsidiaries& s = city->state.subs;
        const unsigned first = s.first(0);
        for (unsigned j = first; j < first + s.count[0] && j < sim::city::kSubsidiaries; ++j) {
            if (s.x[j] < 128 && s.y[j] < 128) {
                grid.level[cell_index(s.x[j], s.y[j])] = render::kOverlayMarker;
            }
        }
    }
}

std::optional<StationRef> station_near(const tr::Network& net, int x, int y) {
    std::optional<StationRef> best;
    int best_d = INT32_MAX;
    const auto look = [&](bool bus, int reach) {
        const tr::StopTable& t = bus ? net.bus_stops : net.stations;
        for (std::size_t i = 0; i < t.count(); ++i) {
            if (!t.active(i)) {
                continue;
            }
            const int d = std::max(std::abs(t.x(i) - x), std::abs(t.y(i) - y));
            if (d <= reach && d < best_d) {
                best_d = d;
                best = StationRef{.bus = bus, .index = i};
            }
        }
    };
    look(true, 1);
    if (best) {
        return best;
    }
    look(false, 4);
    return best;
}

void MapOverlay::set_kind(render::OverlayKind kind) noexcept {
    if (kind != kind_) {
        kind_ = kind;
        valid_ = false;
    }
}

render::OverlayKind MapOverlay::cycle() noexcept {
    set_kind(next_overlay(kind_));
    OA4_LOG_INFO("app", "map overlay: {}", overlay_id(kind_));
    return kind_;
}

bool MapOverlay::refresh(const GameSession& session, std::optional<StationRef> station) {
    if (!active()) {
        return false;
    }
    if (kind_ != render::OverlayKind::catchment) {
        station = std::nullopt;
    }
    const sim::GameState& s = session.state();
    const std::uint64_t stamp = (session.id() << 40U) ^ (static_cast<std::uint64_t>(s.year) << 24U) ^
                                (static_cast<std::uint64_t>(s.month) << 16U) ^
                                (static_cast<std::uint64_t>(s.day) << 8U) ^ s.hour;
    if (valid_ && stamp == stamp_ && station == station_) {
        return false;
    }
    const tr::Network* net = session.network();
    OA4_LOG_SCOPE("MapOverlay::refresh", "kind={} stamp={:#x} station={}", overlay_id(kind_), stamp,
                  station ? static_cast<int>(station->index) : -1);
    grid_.kind = kind_;
    if (net == nullptr) {
        grid_.level.fill(0);
    } else {
        switch (kind_) {
            case render::OverlayKind::land_value:
                compute_land_value(*net, grid_);
                break;
            case render::OverlayKind::population:
                compute_population(*net, grid_);
                break;
            case render::OverlayKind::demand:
                compute_demand(*net, s, grid_);
                break;
            case render::OverlayKind::catchment:
                compute_catchment(*net, station, grid_);
                break;
            case render::OverlayKind::material:
                compute_material(*net, session.city(), grid_);
                break;
            case render::OverlayKind::none:
                break;
        }
    }
    valid_ = true;
    stamp_ = stamp;
    station_ = station;
    picked_ = station.has_value();
    ++computations_;
    return true;
}

std::size_t MapOverlay::tint(render::Framebuffer8& fb, const render::MapViewport& view,
                             std::span<const std::uint8_t> mh, const formats::Palette& palette) {
    if (!active() || !valid_) {
        return 0;
    }
    tinter_.set_palette(palette);
    return tinter_.apply(fb, view, mh, grid_);
}

render::Size draw_overlay_legend(ui::Canvas& canvas, const formats::BitmapFont& font, const formats::Palette& palette,
                                 render::Point at, render::OverlayKind kind, Language language, bool picked,
                                 bool dry_run) {
    constexpr std::int32_t kPad = 4;
    constexpr std::int32_t kLine = 10;
    constexpr std::int32_t kSwatchW = 18;
    constexpr std::int32_t kSwatchH = 8;
    const OverlayLegend legend = overlay_legend(kind, language, picked);
    const auto small = [](const std::string& utf8) { return to_small_text(to_game_text(utf8)); };
    const std::string title = small(legend.title);
    const std::string note = small(legend.note);
    const std::string low = small(legend.low);
    const std::string high = small(legend.high);
    std::int32_t width = std::max(text_px(title), text_px(note));
    std::int32_t y = kPad + 2 * kLine;
    const bool bar = !legend.low.empty();
    if (bar) {
        width = std::max({width, 5 * kSwatchW, text_px(low) + 6 + text_px(high)});
        y += 2 * kLine;
    }
    std::vector<std::pair<int, std::string>> items;
    for (const auto& [level, label] : legend.items) {
        items.emplace_back(level, small(label));
        width = std::max(width, kSwatchW + 4 + text_px(items.back().second));
        y += kLine;
    }
    const render::Size size{width + 2 * kPad, y + kPad - 2};
    if (dry_run) {
        return size;
    }
    const auto swatch = [&](std::int32_t x, std::int32_t sy, int level) {
        canvas.box(x, sy, x + kSwatchW - 1, sy + kSwatchH - 1,
                   nearest_palette_entry(palette, render::overlay_colour(kind, level)));
    };
    canvas.box(at.x, at.y, at.x + size.w - 1, at.y + size.h - 1, ui::colour::black);
    canvas.box(at.x + 1, at.y + 1, at.x + size.w - 2, at.y + size.h - 2, ui::colour::light_grey);
    std::int32_t ty = at.y + kPad;
    ui::draw_text8(canvas, font, title, at.x + kPad, ty, ui::colour::black);
    ty += kLine;
    ui::draw_text8(canvas, font, note, at.x + kPad, ty, ui::colour::black);
    ty += kLine;
    if (bar) {
        for (int level = 1; level <= render::kOverlayBands; ++level) {
            swatch(at.x + kPad + (level - 1) * kSwatchW, ty, level);
        }
        ui::draw_text8(canvas, font, low, at.x + kPad, ty + kLine - 1, ui::colour::black);
        ui::draw_text8(canvas, font, high, at.x + kPad + 5 * kSwatchW - text_px(high), ty + kLine - 1,
                       ui::colour::black);
        ty += 2 * kLine;
    }
    for (const auto& [level, label] : items) {
        swatch(at.x + kPad, ty, level);
        ui::draw_text8(canvas, font, label, at.x + kPad + kSwatchW + 4, ty, ui::colour::black);
        ty += kLine;
    }
    return size;
}

// --- icons of the panel button (#320): own pixel art, 13 x 15 -----------------------------------------------------

namespace {

constexpr OverlayIcon kIconDm{
    ".............", ".............", ".............", ".............", ".###..#...#..",
    ".#..#.##.##..", ".#..#.#.#.#..", ".#..#.#...#..", ".#..#.#...#..", ".#..#.#...#..",
    ".###..#...#..", ".............", ".............", ".aaaaabbbbbb.", ".............",
};

constexpr OverlayIcon kIconUsd{
    ".............", ".............", ".............", "......#......", ".....#####...",
    "....##.#.##..", "....##.#.....", ".....####....", ".......#.##..", "....##.#.##..",
    ".....#####...", "......#......", ".............", ".aaaaabbbbbb.", ".............",
};

constexpr OverlayIcon kIconGbp{
    ".............", ".............", ".............", ".............", "....###......",
    "...#...#.....", "...#.........", "..#####......", "...#.........", "...#.........",
    ".#######.....", ".............", ".............", ".aaaaabbbbbb.", ".............",
};

constexpr OverlayIcon kIconPopulation{
    ".............", ".............", "....##.......", "...####..#...", "..######.###.",
    ".########.###", "..#bb#b#.#a#.", "..#bb#b#.#a#.", "..######.###.", "..#..#.#.###.",
    "..#..#.#.###.", ".............", ".............", ".............", ".............",
};

constexpr OverlayIcon kIconDemand{
    ".............", ".............", ".............", ".##..........", ".##.....#....",
    "####.....#...", "#.#......#...", "..#..######b.", "..#.......#..", ".#.#.....#...",
    ".#.#....#....", ".............", ".............", ".............", ".............",
};

constexpr OverlayIcon kIconCatchment{
    ".............", ".............", "....#####....", "..##.....##..", ".#.........#.",
    ".#.........#.", "#...........#", "#.....b######", "#...........#", ".#.........#.",
    ".#.........#.", "..##.....##..", "....#####....", ".............", ".............",
};

constexpr OverlayIcon kIconMaterial{
    ".............", ".............", ".............", "..#########..", "..##.....##..",
    "..#.#...#.#..", "..#..#.#..#..", "..#...b...#..", "..#..#.#..#..", "..#.#...#.#..",
    "..##.....##..", "..#########..", ".............", ".............", ".............",
};

}  // namespace

OverlayIcon overlay_icon(render::OverlayKind kind, sim::Currency currency) noexcept {
    switch (kind) {
        case render::OverlayKind::land_value:
            return currency == sim::Currency::usd ? kIconUsd : (currency == sim::Currency::gbp ? kIconGbp : kIconDm);
        case render::OverlayKind::population:
            return kIconPopulation;
        case render::OverlayKind::demand:
            return kIconDemand;
        case render::OverlayKind::catchment:
            return kIconCatchment;
        case render::OverlayKind::material:
            return kIconMaterial;
        case render::OverlayKind::none:
            break;
    }
    return {};
}

}  // namespace oa4::app
