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
// A refusal also shows its reason in a small box beside the mouse: the original's message text (DIAL), or the remake's
// own "not possible here" when the original has none. The 8-bit palette has no alpha: a mix is the palette entry
// nearest to the mixed RGB colour, computed once per pair and kept for the palette (PaletteMixer); without a palette
// (test contexts) every other pixel is drawn instead (a checkerboard dither).
#include <array>
#include <cstdint>
#include <optional>
#include <span>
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

// The lines of the reason box for a refused result: the original's message (DIAL) as the message box would wrap it,
// else the remake's own "not possible here".
[[nodiscard]] std::vector<std::string> reason_lines(WindowContext& ctx, const sim::cmd::Result& r);
// Where a w x h box beside `anchor` goes: right of and below it, else the other sides, clamped into `clip` and not
// over `exclude`; nullopt when no side fits. The reason box and the super-project cost readout use it.
[[nodiscard]] std::optional<render::Rect> place_box_beside(render::Point anchor, std::int32_t w, std::int32_t h,
                                                           render::Rect clip, render::Rect exclude);
// The reason box: white, black frame, the lines in the 16-pixel font (8 pixels per character), beside `anchor` (right
// and below, else the other sides), inside `clip` and not over `exclude`. Returns the box (canvas pixels; empty when
// it does not fit).
render::Rect draw_reason_box(ui::Canvas& canvas, const formats::BitmapFont& font, std::span<const std::string> lines,
                             render::Point anchor, render::Rect clip, render::Rect exclude, SavedPixels& saved);

// What the ghost shows for one command.
struct GhostPlan {
    MapPreview preview;
    GhostStyle style = GhostStyle::place;
    std::vector<render::Point> tint;  // refused without a picture: the footprint pixels, tinted red
    std::vector<render::Point> warn;  // pixels tinted amber (a super-project cell where the build step would wait)
    std::vector<std::string> reason;  // lines of the reason box (game encoding); empty = no box
    render::Point anchor{};           // the reason box sits beside it (the mouse)
    render::Rect clip{};              // canvas pixels the ghost and the box may cover
    render::Rect exclude{};           // ... except these (the window the preview belongs to)
};

// The plan for `command` (`remove`: it takes something away), see the header comment. nullopt when the option is off
// or the context cannot preview. `footprint`: canvas pixels for the refused case without a picture.
[[nodiscard]] std::optional<GhostPlan> plan_ghost(WindowContext& ctx, const sim::cmd::Command& command, bool remove,
                                                  std::vector<render::Point> footprint, render::Point anchor,
                                                  render::Rect clip);

// The two layers of a ghost on the canvas: the picture (lowest) and the reason box (top). A tool draws its XOR outline
// between them, so it paints picture -> outline -> box and lifts box -> outline -> picture.
class GhostOverlay {
public:
    void set(std::optional<GhostPlan> plan) { plan_ = std::move(plan); }
    [[nodiscard]] const std::optional<GhostPlan>& plan() const noexcept { return plan_; }
    void paint_picture(WindowContext& ctx);
    void paint_box(WindowContext& ctx);
    void lift_box(WindowContext& ctx);
    void lift_picture(WindowContext& ctx);
    // The map was drawn anew under the overlay: forget the saved pixels and the plan without restoring them.
    void forget() noexcept;
    [[nodiscard]] render::Rect box() const noexcept { return box_rect_; }

private:
    PaletteMixer* mixer(WindowContext& ctx);

    std::optional<GhostPlan> plan_;
    SavedPixels picture_;
    SavedPixels box_;
    render::Rect box_rect_{};
    std::optional<PaletteMixer> mixer_;
};

}  // namespace oa4::app::tools
