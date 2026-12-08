#pragma once
// Ghost preview pixels (remake extra P2, docs/design/ghost-preview.md), shared by the game's BAUVORSCHAU and the map
// editor: the map view as it is and as a command would leave it, both drawn by the real map renderer; the pixels that
// differ are the object, drawn semi-transparent over the map (place), tinted amber (remove), green (a demolition that
// goes through, #81) or red (refused). The
// 8-bit palette has no alpha: a mix is the palette entry nearest to the mixed RGB colour (PaletteMixer); without a
// palette every other pixel is drawn instead (a checkerboard dither).
#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <utility>
#include <vector>

#include "oa4/formats/palette.hpp"
#include "oa4/render/framebuffer.hpp"
#include "oa4/render/geometry.hpp"
#include "oa4/render/magnify.hpp"
#include "oa4/render/map_view.hpp"
#include "oa4/world/map_data.hpp"

namespace oa4::render {

// place_faint: a place ghost at a quarter strength (the super-project hover beside a chosen pick's full ghost, #80).
// remove_ok: what the demolish tool takes away (#81), tinted green like remove_refused is tinted red.
enum class GhostStyle : std::uint8_t { place, place_refused, remove, remove_refused, place_faint, remove_ok };

// Inks of the dither fallback (no palette): black for a refusal, the UI's hover yellow for a removal, the button mark
// green for a demolition.
inline constexpr std::uint8_t kGhostRefusedInk = 0xBB;
inline constexpr std::uint8_t kGhostHighlightInk = 0xB7;
inline constexpr std::uint8_t kGhostOkInk = 0xCB;

// Mixes in the 8-bit palette: each result is the palette entry nearest (squared RGB distance, lowest index on a tie)
// to the mixed colour, computed on first use.
class PaletteMixer {
public:
    explicit PaletteMixer(const formats::Palette& palette);
    [[nodiscard]] const formats::Palette& palette() const noexcept { return palette_; }
    // 50 : 50 of a and b.
    [[nodiscard]] std::uint8_t half(std::uint8_t a, std::uint8_t b);
    // 45 % towards red (refused), towards amber (removed) and towards green (demolished).
    [[nodiscard]] std::uint8_t red(std::uint8_t a);
    [[nodiscard]] std::uint8_t amber(std::uint8_t a);
    [[nodiscard]] std::uint8_t green(std::uint8_t a);

private:
    [[nodiscard]] std::uint8_t nearest(int r, int g, int b) const noexcept;
    [[nodiscard]] std::uint8_t towards(std::array<std::int16_t, 256>& cache, std::uint8_t a, formats::Rgb to);

    formats::Palette palette_;
    std::vector<std::int16_t> half_;  // 256 x 256, -1 = not computed yet
    std::array<std::int16_t, 256> red_{};
    std::array<std::int16_t, 256> amber_{};
    std::array<std::int16_t, 256> green_{};
};

// Canvas pixels an overlay changed, with the values they had; restore() puts them back in reverse order.
class SavedPixels {
public:
    void put(Framebuffer8& fb, Point p, std::uint8_t value);
    void restore(Framebuffer8& fb);
    // Restores (and forgets) the saved pixels inside / outside `rects`; the others stay saved.
    void restore_in(Framebuffer8& fb, std::span<const Rect> rects);
    void restore_outside(Framebuffer8& fb, std::span<const Rect> rects);
    void clear() noexcept { pixels_.clear(); }
    [[nodiscard]] bool empty() const noexcept { return pixels_.empty(); }
    [[nodiscard]] std::size_t size() const noexcept { return pixels_.size(); }

private:
    std::vector<std::pair<Point, std::uint8_t>> pixels_;
};

// The two pictures of a ghost: `area` in canvas pixels, `before` / `after` of its size.
struct GhostPicture {
    Rect area{};  // empty = no picture (nothing on screen changes)
    Framebuffer8 before;
    Framebuffer8 after;
    [[nodiscard]] bool has_picture() const noexcept { return !area.empty(); }
};

// Draws `map` with `view` into `fb` (the caller's map painter).
using MapPaint = std::function<void(Framebuffer8& fb, const world::MapData& map, const MapViewport& view)>;

// Map cells whose picture can differ between the two maps: a byte of MB, MR, MH or MA differs, or the cell's DB row
// (cell type) or DR row (track entry) changed. Cells are map coordinates, row order.
[[nodiscard]] std::vector<Point> changed_cells(const world::MapData& before, const world::MapData& after);

// Fills out.area / before / after: the columns of the changed cells (their diamonds +- 32 pixels, the whole view
// height, so tall sprites and towers fit) drawn from both maps, converted to canvas pixels through `m` and clipped to
// `clip`. `view` is the viewport as drawn (the magnified source picture when m.scale() > 1). Leaves the area empty when
// no cell changed or nothing of them is inside the clip.
void render_ghost_picture(GhostPicture& out, const world::MapData& before, const world::MapData& after,
                          const MapViewport& view, const Magnifier& m, Rect clip, const MapPaint& paint);

// The ghost of `p` on `fb`: every pixel of p.area inside `clip` and outside `exclude` whose before and after differ,
// drawn in `style`.
void draw_ghost(Framebuffer8& fb, const GhostPicture& p, GhostStyle style, PaletteMixer* mixer, Rect clip, Rect exclude,
                SavedPixels& saved);
// `points` (canvas pixels, a refused footprint) outside `exclude` tinted red (`amber`: amber; the dither fallback uses
// the highlight ink).
void tint_points(Framebuffer8& fb, std::span<const Point> points, PaletteMixer* mixer, Rect exclude, SavedPixels& saved,
                 bool amber = false);

}  // namespace oa4::render
