#pragma once
// Drawing helpers shared by the System-menu windows (G10): the look of a chosen button, redrawing an A4.FMT window in
// place and the extra pieces the original draws by code (ui.md 17). Private to src/app/src/windows.
#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "oa4/app/windows/game_window.hpp"
#include "oa4/formats/texts.hpp"
#include "oa4/ui/canvas.hpp"
#include "oa4/ui/desktop.hpp"
#include "oa4/ui/fmt_window.hpp"
#include "oa4/ui/input.hpp"

namespace oa4::app::sysui {

// Palette indices read from the captures of the System-menu windows (local/captures/ui/system, PLT1.COL bank 3).
inline constexpr std::uint8_t kChosenFill = 0xCB;  // the chosen button of a pair / group: green, white text
inline constexpr std::uint8_t kWhite = 0xBF;
inline constexpr std::uint8_t kTextBlack = 0x90;  // pure black of the date field and the slider pole
inline constexpr std::uint8_t kFieldFill = 0x0C;  // date field background (170, 170, 170)
inline constexpr std::uint8_t kMarker = 0xB7;     // yellow cursor mark

// Draw options of an A4.FMT window at `at` whose hit boxes are relative to it.
[[nodiscard]] inline ui::FmtDrawOptions window_options(WindowContext& ctx) {
    ui::FmtDrawOptions options = ctx.desktop().window_defaults;
    options.satellite_stage = ctx.satellite_stage();
    return options;
}

// A table with one box over the whole screen: banners that any click closes (the framework's CloseRule::any_event
// needs something to report).
[[nodiscard]] inline ui::HitTable whole_screen(WindowContext& ctx) {
    const render::Size size = ctx.desktop().canvas().framebuffer().size();
    return {ui::make_box(ui::kHitAbsolute, 1, 0, 0, size.w - 1, size.h - 1), ui::HitEntry{}};
}

// A hit-bearing box record (A B C I b c with w > 0), in file order = hit id - 1000 (ui.md 2.4).
[[nodiscard]] inline bool has_hit_box(const formats::FmtRecord& r) noexcept {
    switch (r.type) {
        case 'A':
        case 'B':
        case 'C':
        case 'I':
        case 'b':
        case 'c':
            return r.numbers.size() >= 4 && r.numbers[2] > 0;
        default:
            return false;
    }
}

// Paints the button of hit index `index` (0-based, window relative records of `window`) as the chosen one: the whole
// box green, its text and any pictogram / text records inside it in white. `at` = window top-left.
inline void paint_chosen(ui::Canvas& canvas, const ui::FmtFonts& fonts, const formats::FmtWindow& window,
                         render::Point at, std::size_t index) {
    if (fonts.asc16l == nullptr) {
        return;
    }
    std::size_t seen = 0;
    const formats::FmtRecord* box = nullptr;
    for (const formats::FmtRecord& r : window.records) {
        if (has_hit_box(r) && seen++ == index) {
            box = &r;
            break;
        }
    }
    if (box == nullptr) {
        return;
    }
    const std::int32_t x = at.x + box->numbers[0];
    const std::int32_t y = at.y + box->numbers[1];
    const std::int32_t w = box->numbers[2];
    const std::int32_t h = box->numbers[3];
    canvas.box(x, y, x + w - 1, y + h - 1, kChosenFill);
    if (!box->text.empty()) {
        const bool left = box->type == 'b' || box->type == 'c';
        const std::int32_t offset = left ? 0 : ui::FmtRenderer::centred_text_offset(w, box->text.size());
        // 3 rows down in an 18-row box, 4 in the 20-row boxes of Spielinfo (oracle picture of window 7).
        ui::draw_text16(canvas, *fonts.asc16l, box->text, x + offset + 1, y + (h - 13) / 2 + 1, kWhite);
    }
    for (const formats::FmtRecord& r : window.records) {
        if ((r.type != '3' && r.type != '4') || r.numbers.size() < 2) {
            continue;
        }
        const std::int32_t tx = at.x + r.numbers[0];
        const std::int32_t ty = at.y + r.numbers[1];
        if (tx >= x && tx < x + w && ty >= y && ty < y + h) {
            ui::draw_text16(canvas, *fonts.asc16l, r.text, tx, ty, kWhite, r.type == '3');
        }
    }
}

// Modern (#319): the chosen cell (the marker) of a hovered or dragged slider takes the yellow of the hover highlight.
inline constexpr std::uint8_t kSliderHot = 0xB7;

// A dotted slider like Spieltakt's (window 10) and the Optionen volumes (ui.md 17): `cells` cells of cell_w x cell_h,
// `pitch` apart, the first at (x, y) in the coordinates of the window's hit offset.
struct DotSlider {
    std::int32_t x = 0;
    std::int32_t y = 0;
    int cells = 0;
    std::int32_t cell_w = 3;
    std::int32_t pitch = 4;
    std::int32_t cell_h = 17;

    // Left edge of cell 0's catch area in Modern: the gap pixels belong to the nearest cell, a tie (the 1-px gap) to
    // the right one.
    [[nodiscard]] constexpr std::int32_t catch_x() const noexcept { return x - (pitch - cell_w + 1) / 2; }

    // The hit grid (ids kind + 246 + cell). The original's: the cells alone, a click in a gap misses. `nearest`
    // (Modern, #216): every column from catch_x() on belongs to a cell, so a click between two dots selects the nearer
    // one.
    [[nodiscard]] ui::HitEntry grid(std::int32_t kind, bool nearest) const noexcept {
        ui::HitEntry g;
        g.kind = kind;
        g.columns = cells;
        g.cell_w = nearest ? pitch : cell_w;
        g.gap_x = nearest ? 0 : pitch - cell_w;
        g.rows = 1;
        g.cell_h = cell_h;
        g.gap_y = 0;
        g.x0 = nearest ? catch_x() : x;
        g.y0 = y;
        return g;
    }

    // Modern hover (#319): the pointer (same coordinates as x, y) is over the slider's cells, gaps included.
    [[nodiscard]] constexpr bool contains(std::int32_t px, std::int32_t py) const noexcept {
        return px >= catch_x() && px < catch_x() + pitch * cells && py >= y && py < y + cell_h;
    }

    // The cell nearest to column `px` (same coordinates as x), clamped to the first / last cell; the same cells the
    // nearest grid reports.
    [[nodiscard]] constexpr int cell_at(std::int32_t px) const noexcept {
        if (cells <= 0 || px <= catch_x()) {
            return 0;
        }
        return std::min(cells - 1, static_cast<int>((px - catch_x()) / pitch));
    }
};

// Modern (#216): a press on a slider cell starts a drag, and while the left button stays down the value follows the
// mouse's column (also above, below or beside the slider) until the release.
class SliderDrag {
public:
    // `which`: the slider (a window with several), >= 0.
    void start(int which) noexcept { which_ = which; }
    void stop() noexcept { which_ = -1; }
    [[nodiscard]] int active() const noexcept { return which_; }
    // The cell of `slider` under the mouse while the drag runs (`origin_x`: canvas x of the slider's coordinates);
    // nullopt when no drag runs or the button is up (the drag then ends).
    [[nodiscard]] std::optional<int> follow(const ui::InputRouter& in, const DotSlider& slider,
                                            std::int32_t origin_x) noexcept {
        if (which_ < 0) {
            return std::nullopt;
        }
        if (!in.left_down()) {
            which_ = -1;
            return std::nullopt;
        }
        return slider.cell_at(in.position().x - origin_x);
    }

private:
    int which_ = -1;
};

}  // namespace oa4::app::sysui
