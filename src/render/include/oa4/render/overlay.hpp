#pragma once
// Modern info overlays on the map view (issue #261): a level 0..6 per map cell, drawn as a tinted diamond over the
// finished map picture. The levels come from the sim state (app/map_overlay.hpp); this file only knows how a level
// looks. The 8-bit framebuffer has no alpha, so each pixel is blended in RGB with the screen palette and stored as
// the nearest palette entry (like the ghost preview and the disabled look, #209).
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "oa4/formats/palette.hpp"
#include "oa4/render/framebuffer.hpp"
#include "oa4/render/geometry.hpp"
#include "oa4/render/map_view.hpp"

namespace oa4::render {

enum class OverlayKind : std::uint8_t { none, land_value, population, demand, catchment, material };
inline constexpr std::size_t kOverlayKindCount = 6;
inline constexpr std::int32_t kOverlayBands = 5;   // levels 1..5 = the value bands, low to high
inline constexpr std::int32_t kOverlayMarker = 6;  // level 6 = a marked source (station block, factory)
inline constexpr std::size_t kOverlayCells = 128U * 128U;
inline constexpr double kOverlayOpacity = 0.45;  // share of the tint over the map picture

// One level per map cell (y * 128 + x); 0 = not tinted.
struct OverlayGrid {
    OverlayKind kind = OverlayKind::none;
    std::array<std::uint8_t, kOverlayCells> level{};
    [[nodiscard]] bool any() const noexcept;
};

// Band 1..5 of `value` in 0..`max_value`: 0 stays 0 (nothing there), the rest is split into five equal bands
// (1 + (value - 1) * 5 / max_value, at most 5; values above max_value are the top band).
[[nodiscard]] std::uint8_t overlay_band(std::uint32_t value, std::uint32_t max_value) noexcept;

// The colour-blind-friendly colours for the land value and demand overlays (#267; the others keep apart already): a
// process-wide switch, set from the settings (Optionen) in a Modern run and never in Classic. The tinter and the
// legend read it at every draw, so the change shows at once.
void set_overlay_colour_blind(bool on) noexcept;
[[nodiscard]] bool overlay_colour_blind() noexcept;

// The colour of `level` (1..6) of `kind`; black for level 0, an unknown level or OverlayKind::none.
[[nodiscard]] formats::Rgb overlay_colour(OverlayKind kind, int level) noexcept;

// Blends `fg` over `bg` at `opacity`, rounded per channel.
[[nodiscard]] formats::Rgb overlay_blend(formats::Rgb fg, formats::Rgb bg, double opacity) noexcept;

// Tints the cells of a grid in a framebuffer. Keeps its palette tables between calls (a new palette rebuilds them).
class OverlayTinter {
public:
    // The palette of the picture being tinted (the screen's: season, hour).
    void set_palette(const formats::Palette& palette);
    // Tints every cell with a level in the map picture `fb` drawn with `view` (`mh`: the 128 x 128 corner heights);
    // only inside view.redraw and the framebuffer. Cells are visited front to back and every pixel is tinted once, so
    // where a high cell hides a low one (hills) only the visible cell's level shows. Returns the pixels changed.
    std::size_t apply(Framebuffer8& fb, const MapViewport& view, std::span<const std::uint8_t> mh,
                      const OverlayGrid& grid);

private:
    [[nodiscard]] std::uint8_t mapped(OverlayKind kind, int level, std::uint8_t pixel);

    formats::Palette palette_{};
    bool have_palette_ = false;
    OverlayKind table_kind_ = OverlayKind::none;
    bool table_safe_ = false;                             // the colour-blind switch the tables were built for
    std::array<std::array<std::int16_t, 256>, 7> lut_{};  // [level][pixel], -1 = not computed yet
    std::vector<std::uint8_t> done_;                      // scratch: pixels of the clip already visited
};

}  // namespace oa4::render
