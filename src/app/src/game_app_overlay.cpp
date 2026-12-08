// GameApp: the Modern map overlays (issue #261, docs/spec/ui.md 20): the O key and the right panel's button, the
// refresh once per game hour, the tint over the map views and the legend. Classic never reaches any of it.
#include <algorithm>
#include <array>

#include "oa4/app/game_app.hpp"
#include "oa4/core/log.hpp"
#include "oa4/render/picking.hpp"
#include "oa4/ui/desktop.hpp"
#include "oa4/ui/fmt_window.hpp"

namespace oa4::app {
namespace {

// The panel's square button (the original's single-view picture, ui.md 4.4.1): column + 26..40 x 385..401.
constexpr std::int32_t kButtonFromColumn = 26;
constexpr std::int32_t kButtonTop = 385;
constexpr std::int32_t kButtonWidth = 15;
constexpr std::int32_t kButtonHeight = 17;
constexpr std::int32_t kLegendMargin = 6;

}  // namespace

bool GameApp::overlay_allowed() const noexcept {
    return !settings_.extras.classic_canvas && screen_ == Screen::map && session_ != nullptr && desk_ != nullptr;
}

render::Rect GameApp::overlay_button_rect(int window) const noexcept {
    const PanelGeometry g = panel_geometry(window);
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
    draw_overlay_button(false);
}

void GameApp::set_overlay_kind(render::OverlayKind kind) {
    if (!overlay_allowed() || kind == overlay_.kind()) {
        return;
    }
    overlay_.set_kind(kind);
    overlay_mouse_ = {-1, -1};
    static_cast<void>(refresh_overlay());
    map_dirty_ = true;
    draw_overlay_button(false);
}

void GameApp::open_overlay_menu(int window) {
    if (!overlay_allowed()) {
        return;
    }
    panel_window_ = window;
    if (const WindowEntry* e = find_window("overlay_menu")) {
        clear_satellite_hover();
        open_registered(*e);
    }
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

// The button is the original's picture with the overlay's icon over its inside. `fresh`: the panel was just drawn, so
// the pixels are the original's and become the base; else the base is put back first (icon change, overlay off).
void GameApp::draw_overlay_button(bool fresh, int window) {
    if (!overlay_allowed()) {
        return;
    }
    if (!fresh && window == 0) {  // an icon change reaches every shown panel (the overlay is one for all views)
        for (int w = 1; w < map_views(); ++w) {
            draw_overlay_button(false, w);
        }
    }
    if (window < 0 || window > 2 || window >= map_views()) {
        return;
    }
    std::vector<std::uint8_t>& base = overlay_base_[static_cast<std::size_t>(window)];
    const render::Rect r = overlay_button_rect(window);
    const ui::CursorPause pause(*desk_);
    const bool hovered = desk_->hover().suspend(desk_->canvas());
    render::Framebuffer8& fb = desk_->canvas().framebuffer();
    if (fresh) {
        base.clear();
        for (std::int32_t y = r.y; y < r.y + r.h; ++y) {
            for (std::int32_t x = r.x; x < r.x + r.w; ++x) {
                base.push_back(fb.at({x, y}));
            }
        }
    } else if (base.size() == static_cast<std::size_t>(r.w * r.h)) {
        std::size_t i = 0;
        for (std::int32_t y = r.y; y < r.y + r.h; ++y) {
            for (std::int32_t x = r.x; x < r.x + r.w; ++x) {
                fb.put({x, y}, base[i++]);
            }
        }
    }
    // The icon is the original's 10 x 9 frame with its glyph and colour bar (#320, #327), on every shown panel.
    if (overlay_.active()) {
        // Colours come from the screen palette; without one (tests) the coloured marks are dark grey.
        const formats::Palette* pal = nullptr;
        if (res_.palettes) {
            const PaletteChoice pc = palette();
            pal = res_.palettes(pc.file, pc.bank);
        }
        const auto rgb = [&](formats::Rgb c) {
            return pal != nullptr ? nearest_palette_entry(*pal, c) : static_cast<std::uint8_t>(ui::colour::dark);
        };
        const render::OverlayKind kind = overlay_.kind();
        std::array<std::uint8_t, 5> band{};
        for (std::size_t i = 0; i < band.size(); ++i) {
            band[i] = rgb(render::overlay_colour(kind, static_cast<int>(i) + 1));
        }
        const std::uint8_t yellow = rgb({0xEB, 0xD3, 0x51});
        const std::uint8_t orange = rgb({0xE3, 0xA2, 0x51});
        const std::uint8_t dark_blue = rgb({0x10, 0x31, 0x96});
        const std::uint8_t mid_blue = rgb({0x71, 0x8A, 0xC2});
        const sim::Currency cur = sim::currency_rules(session_->rules().params.currency).id;
        const OverlayIcon icon = overlay_icon(kind, cur);
        const std::int32_t fx = r.x + kOverlayFrameX;
        const std::int32_t fy = r.y + kOverlayFrameY;
        // The frame's inside keeps the original's shade (the face next to the bevel).
        const std::uint8_t ground = base.size() == static_cast<std::size_t>(r.w * r.h)
                                        ? base[static_cast<std::size_t>(2 * r.w + 2)]
                                        : ui::colour::light_grey;
        fb.fill_rect({fx, fy, kOverlayFrameW, kOverlayFrameH}, ui::colour::black);
        fb.fill_rect({fx + 1, fy + 1, kOverlayIconW, kOverlayIconH}, ground);
        for (std::int32_t y = 0; y < kOverlayIconH; ++y) {
            for (std::int32_t x = 0; x < kOverlayIconW; ++x) {
                const char ch = icon[static_cast<std::size_t>(y)][static_cast<std::size_t>(x)];
                std::uint8_t c = 0;
                if (ch >= 'a' && ch <= 'e') {
                    c = band[static_cast<std::size_t>(ch - 'a')];
                } else {
                    switch (ch) {
                        case '#':
                            c = ui::colour::black;
                            break;
                        case 'Y':
                            c = yellow;
                            break;
                        case 'O':
                            c = orange;
                            break;
                        case 'B':
                            c = dark_blue;
                            break;
                        case 'C':
                            c = mid_blue;
                            break;
                        default:
                            continue;
                    }
                }
                fb.put({fx + 1 + x, fy + 1 + y}, c);
            }
        }
    }
    desk_->hover().resume(desk_->canvas(), hovered);
}

}  // namespace oa4::app
