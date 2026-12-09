// Map screen layout for any canvas size; the rules are listed in map_layout.hpp.
#include "oa4/ui/map_layout.hpp"

#include <algorithm>
#include <cstddef>
#include <exception>

namespace oa4::ui {
namespace {

// Rows/columns of the frame pictures used for lengthening (chosen on the German CD pictures: plain background).
constexpr std::int32_t kTopPictureWidth = 248;  // MENUTTL1 and MENUDAY
constexpr std::int32_t kTitleSplit = 245;       // MENUTTL1: before its 3-column right frame
constexpr std::int32_t kDateSplit = 246;        // MENUDAY: before its 2-column right frame
constexpr std::int32_t kClassicDateX = 392;
// Widescreen top bar (owner decision 2026-12-05): the clock text ends this far from the right edge, the same distance
// as the white title lettering of MENUTTL1 has from the left edge (its first column is x 65).
constexpr std::int32_t kTitleTextLeft = 65;
constexpr std::int32_t kClockTextEnd = 628 - kClassicDateX;  // the clock's last pixel + 1 in MENUDAY (ui.md 1)
constexpr std::int32_t kLowerPanelSplit = 214;               // MENUC3*/C4*: before the 2-row bottom edge
constexpr std::int32_t kQuickPanelSplit = 430;               // MENUQK: same edge
constexpr std::int32_t kBottomBarSplit = 638;                // MENURPT: before the 2-column right frame
constexpr std::int32_t kBottomBarFrame = 2;                  // width of that frame (mirrored on the left in widescreen)
constexpr std::int32_t kSalesBarX = 32;                      // ui.md 11: windows 70-72 at x 32 of the 640 layout
constexpr std::int32_t kMessageBoxFromRight = 416;           // ui.md 3: X = screen width - 416
constexpr std::int32_t kMessageBoxFromBottom = 144;          // Y = 336 at 480

}  // namespace

MapScreenLayout compute_map_screen_layout(render::Size canvas, int satellite_stage) noexcept {
    const std::int32_t w = std::max(canvas.w, kClassicScreen.w);
    const std::int32_t h = std::max(canvas.h, kClassicScreen.h);
    const render::Size extra{w - kClassicScreen.w, h - kClassicScreen.h};
    const int stage = std::clamp(satellite_stage, 1, 3);
    MapScreenLayout l;
    l.screen = {w, h};
    // Top bar: title left, System button centred, the date bar placed so that the clock text ends kTitleTextLeft
    // from the right edge (never left of the System button). The title is lengthened before its right frame up to
    // the button; between the button and the date bar the date bar's plain column 1 is repeated (date_gap); right of
    // it the date bar is lengthened before its frame. At 640 every piece sits where the original has it.
    l.system = {(w - kSystemButtonWidth) / 2, 0};
    const std::int32_t system_end = l.system.x + kSystemButtonWidth;
    const std::int32_t date_x =
        std::clamp(w - kTitleTextLeft - kClockTextEnd, system_end, std::max(system_end, w - kTopPictureWidth));
    l.title = {.at = {0, 0},
               .extra = {l.system.x - kTopPictureWidth, 0},
               .split = {kTitleSplit, 0},
               .source = {kTitleSplit - 1, 0}};
    l.date = {.at = {date_x, 0},
              .extra = {w - date_x - kTopPictureWidth, 0},
              .split = {kDateSplit, 0},
              .source = {kDateSplit - 1, 0}};
    l.date_gap = {system_end, 0, date_x - system_end, kTopBarHeight};
    l.clock_dx = date_x - kClassicDateX;
    const std::int32_t bar_y = h - kBottomBarHeight;
    const std::int32_t bar_x = (w - kBottomBarWidth) / 2;
    l.satellite_x = w - satellite_panel_width(stage);
    // Widescreen: where the centred bar leaves room beside it, the panels run down to the screen bottom and the map
    // view shows under the bar's sides; where it does not (narrow canvases), the old gap fill stays.
    const bool left_open = bar_x >= kLeftPanelWidth;
    const bool right_open = bar_x > 0 && bar_x + kBottomBarWidth <= l.satellite_x;
    const std::int32_t left_extra = extra.h + (left_open ? kBottomBarHeight : 0);
    const std::int32_t right_extra = extra.h + (right_open ? kBottomBarHeight : 0);
    l.lower_panel = {.at = {0, kLowerPanelY},
                     .extra = {0, left_extra},
                     .split = {0, kLowerPanelSplit},
                     .source = {0, kLowerPanelSplit - 1}};
    l.quick_panel = {.at = {0, kTopBarHeight},
                     .extra = {0, left_extra},
                     .split = {0, kQuickPanelSplit},
                     .source = {0, kQuickPanelSplit - 1}};
    l.satellite_panel = {l.satellite_x, kTopBarHeight};
    l.train_panel = {.at = {l.satellite_x, kLowerPanelY},
                     .extra = {0, right_extra},
                     .split = {0, kPanelHeight},
                     .source = {0, kPanelHeight - 1}};
    l.bottom_row = {0, bar_y, w, kBottomBarHeight};
    l.bottom_bar = {.at = {bar_x, bar_y},
                    .extra = {right_open ? 0 : w - bar_x - kBottomBarWidth, 0},
                    .split = {kBottomBarSplit, 0},
                    .source = {kBottomBarSplit - 1, 0}};
    l.bottom_left_gap = {0, bar_y, left_open ? 0 : bar_x, kBottomBarHeight};
    // Only over the map: a bar that touches the left panel keeps the panel's own frame.
    const bool left_frame = left_open && bar_x - kBottomBarFrame >= kLeftPanelWidth;
    l.bottom_left_frame = {bar_x - kBottomBarFrame, bar_y, left_frame ? kBottomBarFrame : 0, kBottomBarHeight};
    l.sales_bar_x = bar_x + kSalesBarX;
    const std::int32_t map_bottom = left_open || right_open ? h : bar_y;
    l.map_view = {kLeftPanelWidth, kTopBarHeight, l.satellite_x - kLeftPanelWidth, map_bottom - kTopBarHeight};
    l.dialog_area = {(w - kClassicScreen.w) / 2, (h - kClassicScreen.h) / 2, kClassicScreen.w, kClassicScreen.h};
    l.message_box = {w - kMessageBoxFromRight, h - kMessageBoxFromBottom};
    return l;
}

std::vector<render::Rect> map_ui_rects(const MapScreenLayout& l, std::int32_t left_panel_right,
                                       const std::vector<render::Rect>& windows) {
    const std::int32_t w = l.screen.w;
    const std::int32_t h = l.screen.h;
    std::vector<render::Rect> out{
        {0, 0, w, kTopBarHeight}, {0, 0, left_panel_right, h}, {l.satellite_x, 0, w - l.satellite_x, h}};
    // The bottom bar with the frame pieces beside it; where the bar is narrower than the canvas the map shows under
    // its sides, so only the bar itself is covered.
    const std::int32_t x0 = l.bottom_left_frame.w > 0 ? l.bottom_left_frame.x : l.bottom_bar.at.x;
    const std::int32_t x1 = l.bottom_bar.at.x + kBottomBarWidth + std::max(l.bottom_bar.extra.w, 0);
    out.push_back({x0, l.bottom_row.y, x1 - x0, l.bottom_row.h});
    out.push_back(l.bottom_left_gap);
    out.insert(out.end(), windows.begin(), windows.end());
    std::erase_if(out, [](const render::Rect& r) { return r.empty(); });
    return out;
}

std::int32_t extension_source(std::int32_t d, std::int32_t length, std::int32_t extra, std::int32_t split,
                              std::int32_t source) noexcept {
    std::int32_t s = d;
    if (extra > 0 && d >= split) {
        s = d < split + extra ? source : d - extra;
    }
    return (d < 0 || s < 0 || s >= length) ? -1 : s;
}

void draw_picture_extended(Canvas& canvas, const formats::IndexedImage& image, const Extension& ext) noexcept {
    const auto w = static_cast<std::int32_t>(image.width);
    const auto h = static_cast<std::int32_t>(image.height);
    if (static_cast<std::size_t>(w) * static_cast<std::size_t>(h) > image.pixels.size()) {
        return;  // malformed picture: the readers never produce one
    }
    const std::int32_t box_w = w + std::max(ext.extra.w, 0);
    const std::int32_t box_h = h + std::max(ext.extra.h, 0);
    // HD art: the pixels belong to this lengthened placement (layer_plane.hpp).
    std::uint16_t previous = canvas.tag();
    try {
        previous = canvas.tag_picture(
            {.image = &image, .at = ext.at, .extra = ext.extra, .split = ext.split, .source = ext.source});
    } catch (const std::exception&) {
        canvas.set_tag(kNoTag);
    }
    for (std::int32_t dy = 0; dy < box_h; ++dy) {
        const std::int32_t sy = extension_source(dy, h, ext.extra.h, ext.split.y, ext.source.y);
        if (sy < 0) {
            continue;
        }
        const std::size_t row = static_cast<std::size_t>(sy) * static_cast<std::size_t>(w);
        for (std::int32_t dx = 0; dx < box_w; ++dx) {
            const std::int32_t sx = extension_source(dx, w, ext.extra.w, ext.split.x, ext.source.x);
            if (sx >= 0) {
                canvas.pixel(ext.at.x + dx, ext.at.y + dy, image.pixels[row + static_cast<std::size_t>(sx)]);
            }
        }
    }
    canvas.set_tag(previous);
}

void fill_from_column(Canvas& canvas, const formats::IndexedImage& image, std::int32_t column,
                      render::Rect area) noexcept {
    const auto w = static_cast<std::int32_t>(image.width);
    const auto h = static_cast<std::int32_t>(image.height);
    if (column < 0 || column >= w || static_cast<std::size_t>(w) * static_cast<std::size_t>(h) > image.pixels.size()) {
        return;
    }
    for (std::int32_t dy = 0; dy < std::min(area.h, h); ++dy) {
        const std::uint8_t v =
            image.pixels[static_cast<std::size_t>(dy) * static_cast<std::size_t>(w) + static_cast<std::size_t>(column)];
        for (std::int32_t dx = 0; dx < area.w; ++dx) {
            canvas.pixel(area.x + dx, area.y + dy, v);
        }
    }
}

}  // namespace oa4::ui
