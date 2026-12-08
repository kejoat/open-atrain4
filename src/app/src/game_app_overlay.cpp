// GameApp: the Modern map overlays (issue #261, docs/spec/ui.md 20): the O key and the right panel's button, the
// refresh once per game hour, the tint over the map views and the legend. Classic never reaches any of it.
#include <algorithm>
#include <climits>
#include <string>

#include "oa4/app/game_app.hpp"
#include "oa4/core/log.hpp"
#include "oa4/render/picking.hpp"
#include "oa4/ui/desktop.hpp"
#include "oa4/ui/fmt_window.hpp"

namespace oa4::app {
namespace {

constexpr std::int32_t kButtonFromColumn = 6;  // the panel's button column: column + 6 .. + 40 (like the BMP box)
constexpr std::int32_t kButtonWidth = 35;
constexpr std::int32_t kButtonTop = 257;  // between the pad (ends at 253) and the movement index (from 280)
constexpr std::int32_t kButtonHeight = 21;
constexpr std::int32_t kLegendMargin = 6;

}  // namespace

bool GameApp::overlay_allowed() const noexcept {
    return !settings_.extras.classic_canvas && screen_ == Screen::map && session_ != nullptr && desk_ != nullptr;
}

render::Rect GameApp::overlay_button_rect() const noexcept {
    const PanelGeometry g = panel_geometry(0);
    return {g.column + kButtonFromColumn, kButtonTop, kButtonWidth, kButtonHeight};
}

void GameApp::cycle_overlay() {
    if (!overlay_allowed()) {
        OA4_LOG_DEBUG("app", "map overlay not changed (classic {}, screen {}, game {})",
                      settings_.extras.classic_canvas, static_cast<int>(screen_), session_ != nullptr);
        return;
    }
    overlay_.cycle();
    overlay_mouse_ = {-1, -1};  // look the station under the mouse up again
    static_cast<void>(refresh_overlay());
    map_dirty_ = true;
    draw_overlay_button();
}

bool GameApp::refresh_overlay() {
    if (!overlay_.active() || !overlay_allowed()) {
        return false;
    }
    const sim::transport::Network* net = session_->network();
    if (overlay_.kind() == render::OverlayKind::catchment && net != nullptr) {
        // The station under the mouse; leaving the map keeps the last one (it stays chosen).
        const render::Point at = desk_->input().position();
        if (at != overlay_mouse_ && layout_.map_view.contains(at)) {
            overlay_mouse_ = at;
            const render::Magnifier m = magnifier();
            const render::Point p = m.scale() > 1 ? m.to_source(at) : at;
            if (const std::optional<render::Pick> pick = render::pick_cell(pick_viewport(), net->map.mh, p)) {
                if (const std::optional<StationRef> st = station_near(*net, pick->cell.x, pick->cell.y)) {
                    overlay_station_ = st;
                }
            }
        }
    }
    return overlay_.refresh(*session_, overlay_station_);
}

void GameApp::tint_overlay(render::Framebuffer8& fb, const render::MapViewport& view) {
    if (!overlay_.active() || !overlay_allowed() || !res_.palettes) {
        return;
    }
    const sim::transport::Network* net = session_->network();
    const PaletteChoice pc = palette();
    const formats::Palette* palette = res_.palettes(pc.file, pc.bank);
    if (net == nullptr || palette == nullptr) {
        return;
    }
    overlay_.tint(fb, view, net->map.mh, *palette);
}

void GameApp::draw_overlay_legend(render::Rect clip) {
    if (!overlay_.active() || !overlay_allowed() || !res_.palettes) {
        return;
    }
    const formats::BitmapFont* font = desk_->resources().fonts.asc08s;
    const PaletteChoice pc = palette();
    const formats::Palette* palette = res_.palettes(pc.file, pc.bank);
    if (font == nullptr || palette == nullptr) {
        return;
    }
    // Bottom left of the map view, above the bottom bar in the widescreen layout.
    const render::Rect view = layout_.map_view;
    const std::int32_t bottom = std::min(view.y + view.h, layout_.bottom_row.y);
    ui::Canvas& canvas = desk_->canvas();
    const bool picked = overlay_.station_picked();
    const render::Size size =
        app::draw_overlay_legend(canvas, *font, *palette, {0, 0}, overlay_.kind(), language(), picked, true);
    const render::Rect box{view.x + kLegendMargin, bottom - size.h - kLegendMargin, size.w, size.h};
    if (render::intersect(box, clip).empty()) {
        return;  // a part of the map redrawn elsewhere does not touch it
    }
    static_cast<void>(
        app::draw_overlay_legend(canvas, *font, *palette, {box.x, box.y}, overlay_.kind(), language(), picked, false));
}

void GameApp::draw_overlay_button() {
    if (!overlay_allowed()) {
        return;
    }
    const formats::BitmapFont* font = desk_->resources().fonts.asc08s;
    if (font == nullptr) {
        return;
    }
    const render::Rect r = overlay_button_rect();
    const ui::CursorPause pause(*desk_);
    ui::Canvas& canvas = desk_->canvas();
    std::uint8_t fill = ui::colour::grey;
    if (overlay_.active() && res_.palettes) {
        const PaletteChoice pc = palette();
        if (const formats::Palette* palette = res_.palettes(pc.file, pc.bank)) {
            const formats::Rgb c = render::overlay_colour(overlay_.kind(), 3);
            std::int32_t best_d = INT32_MAX;
            for (std::size_t i = 0; i < formats::Palette::kColors; ++i) {
                const formats::Rgb p = palette->colors[i];
                const std::int32_t d =
                    (p.r - c.r) * (p.r - c.r) + (p.g - c.g) * (p.g - c.g) + (p.b - c.b) * (p.b - c.b);
                if (d < best_d) {
                    best_d = d;
                    fill = static_cast<std::uint8_t>(i);
                }
            }
        }
    }
    const std::int32_t x2 = r.x + r.w - 1;
    const std::int32_t y2 = r.y + r.h - 1;
    canvas.box(r.x, r.y, x2, y2, ui::colour::black);
    canvas.box(r.x + 1, r.y + 1, x2 - 1, y2 - 1, fill);
    canvas.line(r.x + 1, r.y + 1, x2 - 1, r.y + 1, ui::colour::white);  // light top and left
    canvas.line(r.x + 1, r.y + 1, r.x + 1, y2 - 1, ui::colour::white);
    canvas.line(r.x + 1, y2 - 1, x2 - 1, y2 - 1, ui::colour::dark);  // dark bottom and right
    canvas.line(x2 - 1, r.y + 1, x2 - 1, y2 - 1, ui::colour::dark);
    const std::string caption = to_small_text(to_game_text(overlay_short_name(overlay_.kind(), language())));
    std::int32_t w = 0;
    for (const char c : caption) {
        w += c == ' ' ? 3 : 6;
    }
    ui::draw_text8(canvas, *font, caption, r.x + (r.w - w) / 2, r.y + (r.h - 8) / 2, ui::colour::black);
}

}  // namespace oa4::app
