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

}  // namespace

bool GameApp::overlay_allowed() const noexcept {
    return !settings_.extras.classic_canvas && screen_ == Screen::map && session_ != nullptr && desk_ != nullptr;
}

render::Rect GameApp::overlay_button_rect(int window) const noexcept {
    const PanelGeometry g = panel_geometry(window);
    return {g.column + kButtonFromColumn, kButtonTop, kButtonWidth, kButtonHeight};
}

int GameApp::overlay_view() const noexcept {
    if (dual_ && desk_ != nullptr) {
        if (const std::optional<int> w = view_at(desk_->input().position())) {
            return std::clamp(*w, 0, map_views() - 1);
        }
    }
    return 0;
}

bool GameApp::any_overlay_active() const noexcept {
    for (int w = 0; w < map_views(); ++w) {
        if (overlays_[view_slot(w)].active()) {
            return true;
        }
    }
    return false;
}

void GameApp::cycle_overlay(int window) {
    if (!overlay_allowed()) {
        OA4_LOG_DEBUG("app", "map overlay not changed (classic {}, screen {}, game {})",
                      settings_.extras.classic_canvas, static_cast<int>(screen_), session_ != nullptr);
        return;
    }
    const std::size_t w = view_slot(window);
    overlays_[w].cycle();
    OA4_LOG_INFO("app", "map overlay of view {}: {}", w, overlay_id(overlays_[w].kind()));
    overlay_mouse_[w] = {-1, -1};  // look the station under the mouse up again
    static_cast<void>(refresh_overlay(window));
    map_dirty_ = true;
    draw_overlay_button(false, window);
}

void GameApp::set_overlay_kind(render::OverlayKind kind, int window) {
    const std::size_t w = view_slot(window);
    if (!overlay_allowed() || kind == overlays_[w].kind()) {
        return;
    }
    overlays_[w].set_kind(kind);
    OA4_LOG_INFO("app", "map overlay of view {}: {}", w, overlay_id(kind));
    overlay_mouse_[w] = {-1, -1};
    static_cast<void>(refresh_overlay(window));
    map_dirty_ = true;
    draw_overlay_button(false, window);
}

void GameApp::open_overlay_menu(int window) {
    if (!overlay_allowed()) {
        return;
    }
    panel_window_ = window;
    if (legend_view_ >= 0) {
        // #384: the menu saves the pixels under it; a legend in them would come back behind the closed menu.
        legend_view_ = -1;
        legend_rect_ = {};
        redraw_map_view();
    }
    if (const WindowEntry* e = find_window("overlay_menu")) {
        clear_satellite_hover();
        open_registered(*e);
    }
}

bool GameApp::refresh_overlay(int window) {
    const std::size_t w = view_slot(window);
    MapOverlay& ov = overlays_[w];
    if (!ov.active() || !overlay_allowed()) {
        return false;
    }
    const sim::transport::Network* net = session_->network();
    if (ov.kind() == render::OverlayKind::catchment && net != nullptr) {
        // The station under the mouse in this view; leaving the view keeps the last one (it stays chosen).
        const render::Point at = desk_->input().position();
        const render::Rect area = dual_ ? window_rect(window) : layout_.map_view;
        if (at != overlay_mouse_[w] && area.contains(at)) {
            overlay_mouse_[w] = at;
            render::Point p = at;
            render::MapViewport vp = dual_ ? window_viewport(window) : pick_viewport();
            if (!dual_) {
                const render::Magnifier m = magnifier();
                p = m.scale() > 1 ? m.to_source(at) : at;
            }
            if (const std::optional<render::Pick> pick = render::pick_cell(vp, net->map.mh, p)) {
                if (const std::optional<StationRef> st = station_near(*net, pick->cell.x, pick->cell.y)) {
                    overlay_station_[w] = st;
                }
            }
        }
    }
    // A view that shows the same overlay at the same hour and station shares its levels (computed once, #354).
    const MapOverlay* peer = nullptr;
    for (std::size_t o = 0; o < w; ++o) {
        if (overlays_[o].kind() == ov.kind()) {
            peer = &overlays_[o];
            break;
        }
    }
    return ov.refresh(*session_, overlay_station_[w], peer);
}

bool GameApp::refresh_overlays() {
    bool changed = false;
    for (int w = 0; w < map_views(); ++w) {
        changed = refresh_overlay(w) || changed;
    }
    return changed;
}

void GameApp::tint_overlay(render::Framebuffer8& fb, const render::MapViewport& view, int window) {
    MapOverlay& ov = overlays_[view_slot(window)];
    if (!ov.active() || !overlay_allowed() || !res_.palettes) {
        return;
    }
    const sim::transport::Network* net = session_->network();
    const PaletteChoice pc = palette();
    const formats::Palette* palette = res_.palettes(pc.file, pc.bank);
    if (net == nullptr || palette == nullptr) {
        return;
    }
    ov.tint(fb, view, net->map.mh, *palette);
}

// Where the legend of `window` goes (#355): clear of every open window, the panels, the button and the bottom bar,
// first left of the panel at the button's height, then above that, then the first free spot in the view (bottom left
// first). Nothing free: the first spot, kept inside the view.
render::Rect GameApp::place_overlay_legend(int window, render::Size size) const {
    constexpr std::int32_t kGap = 4;
    constexpr std::int32_t kStep = 8;
    const render::Rect view = window_rect(window);
    const std::int32_t bottom = std::min(view.y + view.h, layout_.bottom_row.y);
    const render::Rect area{view.x, view.y, view.w, std::max(0, bottom - view.y)};
    std::vector<render::Rect> blocked = game_windows_.rects();
    blocked.push_back(layout_.bottom_row);
    blocked.push_back(overlay_button_rect(window));
    for (int w = 0; w < map_views(); ++w) {
        const PanelGeometry g = panel_geometry(w);
        blocked.push_back({g.x_sat, 0, window_right_edge(w) - g.x_sat, canvas_.height()});
    }
    const std::int32_t max_x = std::max(area.x, area.x + area.w - size.w);
    const std::int32_t max_y = std::max(area.y, area.y + area.h - size.h);
    const auto inside = [&](const render::Rect& r) {
        return r.x >= area.x && r.y >= area.y && r.x + r.w <= area.x + area.w && r.y + r.h <= area.y + area.h;
    };
    const auto free_spot = [&](const render::Rect& r) {
        if (!inside(r)) {
            return false;
        }
        return std::none_of(blocked.begin(), blocked.end(),
                            [&](const render::Rect& b) { return !render::intersect(r, b).empty(); });
    };
    const render::Rect button = overlay_button_rect(window);
    const std::int32_t x = std::clamp(area.x + area.w - size.w - kGap, area.x, max_x);
    render::Rect box{x, std::clamp(button.y + button.h - size.h, area.y, max_y), size.w, size.h};
    const render::Rect first = box;
    if (free_spot(box)) {
        return box;
    }
    box.y = first.y - size.h - kGap;  // above
    if (free_spot(box)) {
        return box;
    }
    for (std::int32_t y = max_y - kGap; y >= area.y + kGap; y -= kStep) {
        for (std::int32_t xx = area.x + kGap; xx <= max_x - kGap; xx += kStep) {
            const render::Rect r{xx, y, size.w, size.h};
            if (free_spot(r)) {
                return r;
            }
        }
    }
    return first;
}

// The legend is up only while the pointer is on the overlay button of a view whose overlay is on (#355).
void GameApp::update_overlay_legend() {
    int target = -1;
    // A map tool lets the panel's buttons through, so its window does not hide the legend (#355).
    const bool tool_only = game_windows_.top_passes_panel_events() && !help_.is_open() && !keybind_.is_open() &&
                           !log_window_.is_open() && !insight_.is_open() && !flow_.active() && !windows_.is_open() &&
                           notices_.empty() && !picture_show_.is_open() && mod_dialogs_.empty();
    if (overlay_allowed() && (!modal_open() || tool_only) && desk_ != nullptr) {
        const render::Point at = desk_->input().position();
        for (int w = 0; w < map_views(); ++w) {
            if (overlays_[view_slot(w)].active() && overlay_button_rect(w).contains(at)) {
                target = w;
                break;
            }
        }
    }
    const bool picked = target >= 0 && overlays_[view_slot(target)].station_picked();
    const render::OverlayKind kind = target >= 0 ? overlays_[view_slot(target)].kind() : render::OverlayKind::none;
    if (target == legend_view_ && kind == legend_kind_ && picked == legend_picked_) {
        return;
    }
    legend_view_ = target;
    legend_kind_ = kind;
    legend_picked_ = picked;
    legend_rect_ = {};
    if (target >= 0) {
        render::Size size{170, 70};  // without a font (tests) a plausible size
        const formats::BitmapFont* font = desk_->resources().fonts.asc08s;
        const PaletteChoice pc = palette();
        const formats::Palette* pal = res_.palettes ? res_.palettes(pc.file, pc.bank) : nullptr;
        if (font != nullptr && pal != nullptr) {
            size = app::draw_overlay_legend(desk_->canvas(), *font, *pal, {0, 0}, kind, language(), picked, true);
        }
        legend_rect_ = place_overlay_legend(target, size);
        OA4_LOG_DEBUG("app", "overlay legend of view {} at {},{} {}x{}", target, legend_rect_.x, legend_rect_.y,
                      legend_rect_.w, legend_rect_.h);
    }
    map_dirty_ = true;  // the map picture brings the covered pixels back, or carries the legend
}

void GameApp::draw_overlay_legend(render::Rect clip) {
    if (legend_view_ < 0 || !overlay_allowed() || !res_.palettes || render::intersect(legend_rect_, clip).empty()) {
        return;
    }
    const formats::BitmapFont* font = desk_->resources().fonts.asc08s;
    const PaletteChoice pc = palette();
    const formats::Palette* palette = res_.palettes(pc.file, pc.bank);
    if (font == nullptr || palette == nullptr) {
        return;
    }
    static_cast<void>(app::draw_overlay_legend(desk_->canvas(), *font, *palette, {legend_rect_.x, legend_rect_.y},
                                               legend_kind_, language(), legend_picked_, false));
}

// The button is the original's picture with the overlay's icon over its inside. `fresh`: the panel was just drawn, so
// the pixels are the original's and become the base; else the base is put back first (icon change, overlay off).
void GameApp::draw_overlay_button(bool fresh, int window) {
    if (!overlay_allowed()) {
        if (desk_) {  // Classic: the highlight inverts the whole button again
            const bool was = desk_->hover().suspend(desk_->canvas());
            desk_->hover().set_keep({});
            desk_->hover().resume(desk_->canvas(), was);
        }
        return;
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
    if (overlays_[static_cast<std::size_t>(window)].active()) {
        // Colours come from the screen palette; without one (tests) the coloured marks are dark grey.
        const formats::Palette* pal = nullptr;
        if (res_.palettes) {
            const PaletteChoice pc = palette();
            pal = res_.palettes(pc.file, pc.bank);
        }
        const auto rgb = [&](formats::Rgb c) {
            return pal != nullptr ? nearest_palette_entry(*pal, c) : static_cast<std::uint8_t>(ui::colour::dark);
        };
        const render::OverlayKind kind = overlays_[static_cast<std::size_t>(window)].kind();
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
    // #392: the hover highlight inverts a button's face; the icon frames stay as drawn so the icon remains visible.
    std::vector<render::Rect> keep;
    for (int w = 0; w < map_views(); ++w) {
        if (overlays_[static_cast<std::size_t>(w)].active()) {
            const render::Rect b = overlay_button_rect(w);
            keep.push_back({b.x + kOverlayFrameX, b.y + kOverlayFrameY, kOverlayFrameW, kOverlayFrameH});
        }
    }
    desk_->hover().set_keep(std::move(keep));
    desk_->hover().resume(desk_->canvas(), hovered);
}

}  // namespace oa4::app
