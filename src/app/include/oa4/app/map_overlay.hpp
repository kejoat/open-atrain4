#pragma once
// Modern map overlays (issue #261, docs/spec/ui.md 20): land value, population density, passenger demand, station
// catchment and material piles / sources as a tinted layer over the map view, with a legend. The levels are read
// from the running game (docs/spec/city-and-market.md 1.8, 1.9, 2; transport.md 5.1, 5.3); nothing is stored in the
// game and Classic never calls any of this.
//
//   MapOverlay overlay;
//   overlay.cycle();                              // O key or the panel button
//   overlay.refresh(session, hovered_station);    // at most once per game hour, or when the station changes
//   overlay.tint(fb, view, mh, palette);          // after the map picture is drawn
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "oa4/app/session.hpp"
#include "oa4/app/texts.hpp"
#include "oa4/formats/font.hpp"
#include "oa4/formats/palette.hpp"
#include "oa4/render/framebuffer.hpp"
#include "oa4/render/geometry.hpp"
#include "oa4/render/map_view.hpp"
#include "oa4/render/overlay.hpp"
#include "oa4/sim/city/state.hpp"
#include "oa4/sim/currency.hpp"
#include "oa4/sim/game_state.hpp"
#include "oa4/sim/transport/network.hpp"
#include "oa4/ui/canvas.hpp"

namespace oa4::app {

// A railway station (AS record) or a bus stop (SB record).
struct StationRef {
    bool bus = false;
    std::size_t index = 0;
    friend bool operator==(const StationRef&, const StationRef&) = default;
};

// Radius of the freight reach of a station in cells (transport.md 5.3: the material search around it).
inline constexpr int kCatchmentRadius = 18;

// The next overlay in the cycle none, land value, population, demand, catchment, material, none.
[[nodiscard]] render::OverlayKind next_overlay(render::OverlayKind kind) noexcept;
// Stable text id ("land_value", ...), as the log and the tests name it.
[[nodiscard]] std::string_view overlay_id(render::OverlayKind kind) noexcept;
// The name of the overlay (UTF-8), and a label of at most five characters for the panel button.
[[nodiscard]] std::string_view overlay_name(render::OverlayKind kind, Language language) noexcept;
[[nodiscard]] std::string_view overlay_short_name(render::OverlayKind kind, Language language) noexcept;

// The palette entry nearest to `c` (the legend swatches, the button icon and the menu marks).
[[nodiscard]] std::uint8_t nearest_palette_entry(const formats::Palette& palette, formats::Rgb c) noexcept;

// The icon drawn into the right panel's square button (#320): the original's 10 x 9 frame (at button column 2, row 4)
// holds 8 x 7 pixels as text rows, the last row being the colour bar. '.' = the button's ground, '#' = black,
// 'Y' / 'O' = yellow / orange, 'B' / 'C' = dark / mid blue (catchment centre and radius), 'a'..'e' = the overlay's five
// legend band colours. Land value shows the edition's currency sign (DM, $ or the pound); none has no icon (the button
// stays as the original draws it).
inline constexpr std::int32_t kOverlayFrameX = 2;
inline constexpr std::int32_t kOverlayFrameY = 4;
inline constexpr std::int32_t kOverlayFrameW = 10;
inline constexpr std::int32_t kOverlayFrameH = 9;
inline constexpr std::int32_t kOverlayIconW = 8;
inline constexpr std::int32_t kOverlayIconH = 7;
using OverlayIcon = std::array<std::string_view, kOverlayIconH>;
[[nodiscard]] OverlayIcon overlay_icon(render::OverlayKind kind, sim::Currency currency) noexcept;

// What the legend of an overlay says (UTF-8). `low` / `high` label the five-band colour bar (empty: no bar); `items`
// are single swatches of one level (level 1..6) with their meaning.
struct OverlayLegend {
    std::string title;
    std::string note;
    std::string low;
    std::string high;
    std::vector<std::pair<int, std::string>> items;
};
// `picked`: a station is chosen (catchment overlay: its own area, else all stations).
[[nodiscard]] OverlayLegend overlay_legend(render::OverlayKind kind, Language language, bool picked);

// --- the levels of each overlay, from the transport model (the city blocks are in net.city) ---------------------
namespace tr = sim::transport;

// Land value: the price class of every cell (city-and-market.md 2: min(15, (9 landclass + 2 c0 + c1 + 3 c2 + c3) / 16
// + 1)); the five bands split 1..peak, the highest class on this map.
void compute_land_value(const tr::Network& net, render::OverlayGrid& grid);
// Population density: per 8 x 8 block ((c1 + c2 + c3) / 2 + c0) / 2 of its city-block nibbles (the population index of
// city-and-market.md 1.9 for one block); the five bands split 1..peak, the densest block of this map; 0 = nothing
// built.
void compute_population(const tr::Network& net, render::OverlayGrid& grid);
// Passenger demand: demand(x, y) of transport.md 5.1 for each block at the current hour and day type, relative to the
// block with the most demand now (band of 0..peak). It changes with the hour: the morning and the evening peak.
void compute_demand(const tr::Network& net, const sim::GameState& state, render::OverlayGrid& grid);
// Station catchment of `station` (nullopt: every station, blocks and anchors only): the 8 x 8 blocks of the head car at
// its stopping cells are where its passengers come from (demand reads the head, transport.md 5.1; platform cell +- half
// the longest train along the axis, a bus: the stop cell), level 5; a chosen railway station also reaches the freight
// within kCatchmentRadius cells of its first track cell (5.3), level 3; the anchor cell is level 6. Bus stops
// carry passengers only.
void compute_catchment(const tr::Network& net, std::optional<StationRef> station, render::OverlayGrid& grid);
// Material: the stock piles of every cell (the DR pieces 0xFB..0xFE = 1..4 units on any of its 12 levels, 1.8),
// band 1..5 of 1..8 units; the factories (category 0 subsidiaries, the producers of 1.8) are level 6. Where trains
// carry it is not in the state, so the flow shows as the sources and the stock they leave.
void compute_material(const tr::Network& net, const sim::city::City* city, render::OverlayGrid& grid);

// The station or bus stop whose anchor is nearest to map cell (x, y), within 4 cells (a railway station is up to 7
// cells long; a bus stop is its one cell, 1 cell tolerance); nullopt when none.
[[nodiscard]] std::optional<StationRef> station_near(const tr::Network& net, int x, int y);

class MapOverlay {
public:
    [[nodiscard]] render::OverlayKind kind() const noexcept { return kind_; }
    [[nodiscard]] bool active() const noexcept { return kind_ != render::OverlayKind::none; }
    void set_kind(render::OverlayKind kind) noexcept;
    // To the next overlay (next_overlay); returns the new one.
    render::OverlayKind cycle() noexcept;
    // Recomputes the levels when something they read changed: the overlay, the game hour (or another game), the
    // station of the catchment overlay. Returns true when the picture must be drawn again. `net` may be null (no
    // transport model: nothing is tinted).
    // `peer`: another view's overlay; when it holds the same levels (kind, hour, station) they are copied, not computed
    // again (#354).
    bool refresh(const GameSession& session, std::optional<StationRef> station, const MapOverlay* peer = nullptr);
    [[nodiscard]] const render::OverlayGrid& grid() const noexcept { return grid_; }
    [[nodiscard]] bool station_picked() const noexcept { return picked_; }
    // How often the levels were computed (tests: no work between hours).
    [[nodiscard]] std::size_t computations() const noexcept { return computations_; }
    // Tints the map picture in `fb` (see render::OverlayTinter::apply); 0 when no overlay is on.
    std::size_t tint(render::Framebuffer8& fb, const render::MapViewport& view, std::span<const std::uint8_t> mh,
                     const formats::Palette& palette);

private:
    render::OverlayKind kind_ = render::OverlayKind::none;
    render::OverlayGrid grid_{};
    render::OverlayTinter tinter_{};
    bool valid_ = false;  // grid_ holds the levels of stamp_
    std::uint64_t stamp_ = 0;
    std::optional<StationRef> station_{};
    bool picked_ = false;
    std::size_t computations_ = 0;
};

// Draws the legend of `kind` into `area` of `canvas` (a grey box with the title, the colour bar and the notes), text
// in the 8-pixel small font. Returns the size the legend needs (`area` is only its top-left corner then): call with
// `dry_run` to measure. Swatches use the palette entry nearest to each colour.
[[nodiscard]] render::Size draw_overlay_legend(ui::Canvas& canvas, const formats::BitmapFont& font,
                                               const formats::Palette& palette, render::Point at,
                                               render::OverlayKind kind, Language language, bool picked, bool dry_run);

}  // namespace oa4::app
