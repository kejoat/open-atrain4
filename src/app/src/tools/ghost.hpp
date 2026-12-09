#pragma once
// Remake extra P2, ghost preview and removal highlight (docs/design/ghost-preview.md). Display only, off in the
// vanilla reference (Classic canvas) and whenever Optionen > BAUVORSCHAU is AUS; then nothing here draws a pixel.
//
// The tool runs its command on a copy (WindowContext::preview_map, the real validation of cmd::preview) and gets the
// map view drawn by the real renderer before and after it. The pixels that differ are the object:
//
//   place           the new pixels mixed 50 % over the map (semi-transparent)
//   place_refused   the same, tinted red first; the picture comes from the same command without the cash and material
//                   tests (`free`, the map editor's path) - refused even then: the footprint cells tinted red
//   remove          the pixels that would disappear, tinted amber and mixed 50 % with what remains behind them
//   remove_refused  the pixels that would disappear, tinted red
//
// A refusal shows only the red ghost; its reason is the message box of the click (as in the original). The 8-bit
// palette has no alpha: a mix is the palette entry nearest to the mixed RGB colour, computed once per pair and kept for
// the palette (PaletteMixer); without a palette (test contexts) every other pixel is drawn instead (a checkerboard
// dither).
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "oa4/app/windows/game_window.hpp"
#include "oa4/formats/font.hpp"
#include "oa4/formats/palette.hpp"
#include "oa4/render/framebuffer.hpp"
#include "oa4/render/ghost.hpp"
#include "oa4/ui/canvas.hpp"

namespace oa4::app::tools {

// The pixel work is shared with the map editor (oa4/render/ghost.hpp).
using render::draw_ghost;
using render::GhostStyle;
using render::kGhostHighlightInk;
using render::kGhostRefusedInk;
using render::PaletteMixer;
using render::SavedPixels;
using render::tint_points;

// What the ghost shows for one command.
struct GhostPlan {
    MapPreview preview;
    GhostStyle style = GhostStyle::place;
    std::vector<render::Point> tint;  // refused without a picture: the footprint pixels, tinted red
    std::vector<render::Point> warn;  // pixels tinted amber (a super-project cell where the build step would wait)
    render::Rect clip{};              // canvas pixels the ghost may cover
    render::Rect exclude{};           // ... except these (the window the preview belongs to)
};

// Where a map-layer decoration of a tool may paint (render/paint_region.hpp): `clip` minus `own_window` (the tool or
// dialog the preview belongs to) and minus every UI rectangle over the map (WindowContext::ui_overlay_rects, empty in
// Classic). Ghosts, red footprints, outlines and drag lines all use it (ghost-preview.md "Map layer and UI").
[[nodiscard]] render::PaintRegion map_paint_region(WindowContext& ctx, render::Rect clip, render::Rect own_window = {});

// The plan for `command` (`remove`: it takes something away), see the header comment. nullopt when the option is off
// or the context cannot preview. `footprint`: canvas pixels for the refused case without a picture.
[[nodiscard]] std::optional<GhostPlan> plan_ghost(WindowContext& ctx, const sim::cmd::Command& command, bool remove,
                                                  std::vector<render::Point> footprint, render::Rect clip);
// The refused picture of a building tool whose site is occupied (#78): building_place / building_replace drawn as if
// the site were clear (sim::city::building_sketch on copies of the city and network, WindowContext::preview_network).
// nullopt for other commands, without a city model or game state, or when the sketch is refused too (track, water).
[[nodiscard]] std::optional<MapPreview> building_sketch_preview(WindowContext& ctx, const sim::cmd::Command& command,
                                                                render::Rect clip);

// The ghost picture on the canvas, below the tool's XOR outline: a tool paints picture -> outline and lifts
// outline -> picture.
class GhostOverlay {
public:
    void set(std::optional<GhostPlan> plan) { plan_ = std::move(plan); }
    [[nodiscard]] const std::optional<GhostPlan>& plan() const noexcept { return plan_; }
    void paint_picture(WindowContext& ctx);
    void lift_picture(WindowContext& ctx);
    // The map was drawn anew under the overlay: forget the saved pixels and the plan without restoring them.
    void forget() noexcept;

private:
    PaletteMixer* mixer(WindowContext& ctx);

    std::optional<GhostPlan> plan_;
    SavedPixels picture_;
    std::optional<PaletteMixer> mixer_;
};

}  // namespace oa4::app::tools
