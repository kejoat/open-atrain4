#pragma once
// `A4.FMT` window drawing (docs/spec/ui.md section 2): frame, corner pixels, every record type, hit boxes.
#include <cstdint>
#include <optional>
#include <utility>

#include "oa4/formats/font.hpp"
#include "oa4/formats/texts.hpp"
#include "oa4/ui/canvas.hpp"
#include "oa4/ui/hit.hpp"
#include "oa4/ui/tile_picture.hpp"

namespace oa4::ui {

// Palette indices used by the window system.
namespace colour {
inline constexpr std::uint8_t grey = 0x0B;        // button fill, rules
inline constexpr std::uint8_t light_grey = 0x0F;  // window interior
inline constexpr std::uint8_t dark = 0x90;        // corner pixels
inline constexpr std::uint8_t black = 0xBB;       // frame border and text
inline constexpr std::uint8_t white = 0xBF;       // title bar and value boxes
inline constexpr std::uint8_t hover_yellow = 0xB7;
}  // namespace colour

struct FmtFonts {
    const formats::BitmapFont* asc16l = nullptr;
    const formats::BitmapFont* asc16s = nullptr;
    const formats::BitmapFont* asc08l = nullptr;
    const formats::BitmapFont* asc08s = nullptr;
};

struct FmtDrawOptions {
    // Satellite stage (1..3) of the map screen: the top-right corner pixel is drawn from stage 2 on. With stage 1 the
    // original's pixel depends on stale stack contents (spec 2.2); it is left out here.
    int satellite_stage = 3;  // 3 = the state seen in the captures of the title and the map screen
    // Windows 70-72 (the sales bar): clip rectangle and text clip columns, as set up by the caller. Without them
    // every window clips to the whole screen.
    std::optional<ClipRect> bar_clip = std::nullopt;
    std::optional<std::pair<std::int32_t, std::int32_t>> bar_text_clip = std::nullopt;
    // Hit boxes: first index (ids are 1000 + index) and the origin subtracted from the box coordinates. Default
    // origin = the window position, so the boxes are window relative and the event call uses offset (X, Y).
    std::int32_t hit_base = 0;
    std::optional<render::Point> hit_origin = std::nullopt;
};

struct DrawnWindow {
    std::uint32_t id = 0;
    render::Rect rect{};  // x, y, w, h on the screen
    HitTable hits;        // kind-2 entries followed by an end entry (kind 0)
    // Records that were skipped: P widgets (drawn by the windows), I/J pictures when the renderer has no tile
    // pictures (no sprites loaded).
    std::size_t skipped_records = 0;
};

class FmtRenderer {
public:
    // `fmt` and `pictures` must outlive the renderer. Without `pictures` the I / J boxes stay plain grey.
    FmtRenderer(const formats::A4Fmt& fmt, FmtFonts fonts, TilePictures* pictures = nullptr)
        : fmt_(&fmt), fonts_(fonts), pictures_(pictures) {}

    // Draws window `id` (position index) with its top-left corner at (x, y). Throws formats::FormatError for an id
    // outside the file. An empty window (0 x 0) draws nothing. Restores the canvas clip before returning.
    DrawnWindow draw(Canvas& canvas, std::uint32_t id, std::int32_t x, std::int32_t y,
                     const FmtDrawOptions& options = {}) const;

    // The 16-entry colour code map of `L` records (spec 2.3).
    [[nodiscard]] static std::uint8_t map_line_colour(std::int32_t code) noexcept;
    // Offset of centred box text (spec 2.3): ((w - 8 * len - 1) div 2) - 1 in unsigned 16-bit arithmetic, so a text
    // wider than the box gives a huge offset and is not visible.
    [[nodiscard]] static std::int32_t centred_text_offset(std::int32_t width, std::size_t length) noexcept;

private:
    const formats::A4Fmt* fmt_;
    FmtFonts fonts_;
    TilePictures* pictures_;
};

}  // namespace oa4::ui
