// GameApp: the right panel of the map windows (docs/spec/ui.md 4.4, formats/maps.md "Satellite map", "Camera
// limits"): satellite stages, map, bar and view marker, the pad and the movement index, the map-window windows
// (ANZEIGE, 180 degrees, EBENE, CODES), the dual view and SCHNELLGANG. Written from the spec (clean room, ADR 0009).
#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "oa4/app/game_app.hpp"
#include "oa4/app/windows/bmp_export.hpp"
#include "oa4/core/log.hpp"
#include "oa4/render/full_map.hpp"
#include "oa4/render/satellite.hpp"
#include "oa4/sim/commands/command.hpp"
#include "oa4/ui/map_scroll.hpp"
#include "oa4/world/game_tables.hpp"
#include "tools/building_tools.hpp"

namespace oa4::app {
namespace {

constexpr std::array<std::int32_t, 3> kSatBoxRight{35, 75, 138};  // map box x2 by stage (DS:0x4850 patch)
constexpr int kFastForwardSpeed = 80;
constexpr std::int32_t kViewLeft = 32;              // DS:0xA0CC: left edge of a map window, also the screen origin x
constexpr std::int32_t kBmpWindowFromColumn = 152;  // window 29 at x 440 = the right column 592 - 152 (1177:0004)
constexpr std::int32_t kBmpWindowY = 232;

[[nodiscard]] std::int32_t sat_box_right(int stage) noexcept {
    return kSatBoxRight[static_cast<std::size_t>(std::clamp(stage, 1, 3) - 1)];
}

}  // namespace

// --- geometry ---------------------------------------------------------------------------------------------------

std::int32_t GameApp::split() const noexcept {
    if (settings_.extras.classic_canvas) {
        return split_;  // DS:0x0EA6: 320..448 in steps of 32 (the save keeps it)
    }
    if (triple_) {
        if (const std::optional<TripleSplit> t = triple_layout()) {
            return t->split1;  // #187: three equally wide views
        }
    }
    // Modern (#126, #127): window 1's panel is placed by its centre as a fraction of the map area (centred by
    // default), so the layout follows any canvas; both views keep a usable width.
    const std::int32_t left = kViewLeft;
    const std::int32_t right = layout_.satellite_x;
    const std::int32_t width = ui::satellite_panel_width(views_[1].stage);
    const auto centre = static_cast<std::int32_t>(std::lround(left + wide_split_ * (right - left)));
    std::int32_t x = centre - width / 2;
    const std::int32_t lo = left + kDualMinView;
    const std::int32_t hi = right - kDualMinView - width;
    x = lo <= hi ? std::clamp(x, lo, hi) : left + (right - left - width) / 2;
    return x + width;
}

std::optional<TripleSplit> GameApp::triple_layout() const noexcept {
    if (settings_.extras.classic_canvas) {
        return std::nullopt;
    }
    return triple_split(kViewLeft, layout_.satellite_x, ui::satellite_panel_width(views_[1].stage),
                        ui::satellite_panel_width(views_[2].stage));
}

void GameApp::set_wide_split(std::int32_t panel_left) {
    const std::int32_t left = kViewLeft;
    const std::int32_t right = layout_.satellite_x;
    const std::int32_t width = ui::satellite_panel_width(views_[1].stage);
    if (right <= left || triple_) {  // #187: three views have fixed places
        return;
    }
    const double ratio =
        std::clamp(static_cast<double>(panel_left + width / 2 - left) / static_cast<double>(right - left), 0.0, 1.0);
    if (ratio == wide_split_) {
        return;
    }
    const std::int32_t before = split();
    wide_split_ = ratio;
    if (split() != before) {
        OA4_LOG_DEBUG("app", "dual view: window 1's panel moved to x {} (split {})", split() - width, split());
        clear_satellite_hover();
        redraw_dual_panel();
    }
}

std::int32_t GameApp::window_right_edge(int window) const noexcept {
    if (window == 2) {
        const std::optional<TripleSplit> t = triple_layout();
        return t ? t->split2 : kViewLeft + ui::satellite_panel_width(views_[2].stage);
    }
    if (window == 1) {
        return split();
    }
    return layout_.satellite_x + ui::satellite_panel_width(views_[0].stage);
}

PanelGeometry GameApp::panel_geometry(int window) const noexcept {
    const int stage = views_[view_slot(window)].stage;
    const std::int32_t right = window_right_edge(window);
    return {.x_sat = right - ui::satellite_panel_width(stage),
            .column = right - kPanelColumn,
            .stage = stage,
            .trim_fast_edge = !settings_.extras.classic_canvas,
            .bmp = !settings_.extras.classic_canvas,
            .wide_box = !settings_.extras.classic_canvas};
}

render::Rect GameApp::window_rect(int window) const noexcept {
    const render::Rect& v = layout_.map_view;
    if (window == 2) {
        return {kViewLeft, v.y, panel_geometry(2).x_sat - kViewLeft, v.h};
    }
    if (window == 1) {
        // With three views (#187) window 1 starts right of window 2's panel.
        const std::int32_t left = triple_ ? window_right_edge(2) : kViewLeft;
        return {left, v.y, panel_geometry(1).x_sat - left, v.h};
    }
    if (dual_) {
        return {split(), v.y, layout_.satellite_x - split(), v.h};  // 3df6:1ef0: window 0 starts at DS:0x0EA6
    }
    return v;
}

render::CameraBounds GameApp::window_bounds(int window) const noexcept {
    render::CameraLimitOptions o;
    o.single_window = !dual_;
    if (const std::optional<std::int32_t> shift = column_shift(window)) {
        o.dual_shift = *shift;
    }
    return render::camera_limits(limit_rect(window_rect(window)), views_[view_slot(window)].zoom, o);
}

std::optional<std::int32_t> GameApp::column_shift(int window) const noexcept {
    if (dual_ && window == 0) {
        // 1e19:0248: window 0 moves both x limits by -z * ((DS:0x2E46 + 6a1a:4B28) / 32), window 1's map box end.
        const PanelGeometry g1 = panel_geometry(1);
        return g1.x_sat + sat_box_right(g1.stage);
    }
    if (triple_ && window == 1) {
        return window_rect(1).x - kViewLeft;  // #187: like window 0, window 1 draws from x 32 and shows from here
    }
    return std::nullopt;
}

render::Rect GameApp::limit_rect(render::Rect view) const noexcept {
    // Widescreen (#132): the view runs under the centred bottom bar, but the original's last rows must stay above it,
    // so the limits are those of a view that ends at the bar. Classic and narrow canvases end there anyway.
    const std::int32_t bar = layout_.bottom_row.y;
    if (view.y + view.h > bar) {
        view.h = std::max<std::int32_t>(0, bar - view.y);
    }
    return view;
}

render::MapViewport GameApp::window_viewport(int window) const noexcept {
    const MapWindowView& v = views_[view_slot(window)];
    const render::Rect rect = window_rect(window);
    render::Camera camera = window_camera(window);
    if (v.rotated) {
        camera = render::rotated_camera(camera, rect, v.zoom, window_bounds(window));  // 1177:0ea6
    }
    render::MapViewport vp = render::make_viewport(camera, rect, v.level, v.zoom, v.rotated);
    vp.origin = {kViewLeft, rect.y};                   // all windows draw from (32, 16); the rectangle is only the clip
    vp.world_edge = !settings_.extras.classic_canvas;  // Modern: a clean map edge (#132)
    vp.portal_tunnels = !settings_.extras.classic_canvas;  // Modern: portals as tunnel mouths (#133)
    vp.pixel_clip = !settings_.extras.classic_canvas;      // Modern: edges off the 8-pixel grid (#185)
    return vp;
}

// --- drawing ----------------------------------------------------------------------------------------------------

void GameApp::draw_panel(int window, bool pictures, bool satellite) {
    if (!desk_) {
        return;
    }
    const PanelGeometry g = panel_geometry(window);
    const ui::CursorPause pause(*desk_);
    if (pictures) {  // 3df6:034e: MENUSAT<stage> and MENUSAT<A|B|C> (window 0's come with the frame)
        desk_->draw_picture("MENUSAT" + std::to_string(g.stage) + ".256", g.x_sat, 16);
        const std::string lower = std::string{"MENUSAT"} + static_cast<char>('A' + g.stage - 1) + ".256";
        // Modern (#126, #185): window 1's panel column runs down to the canvas bottom (its last row repeated), as the
        // map views beside it do; the bottom bar stays on top. Classic: the original's 640x480, nothing to lengthen.
        const std::int32_t bottom = settings_.extras.classic_canvas ? layout_.bottom_row.y : layout_.screen.h;
        const std::int32_t extra = bottom - (ui::kLowerPanelY + ui::kPanelHeight);
        const formats::IndexedImage* image =
            desk_->resources().pictures != nullptr ? desk_->resources().pictures->picture(lower) : nullptr;
        if (window >= 1 && extra > 0 && image != nullptr) {
            ui::draw_picture_extended(desk_->canvas(), *image,
                                      {.at = {g.x_sat, ui::kLowerPanelY},
                                       .extra = {0, extra},
                                       .split = {0, ui::kPanelHeight},
                                       .source = {0, ui::kPanelHeight - 1}});
            redraw_bar_over(window_column(window));
        } else {
            desk_->draw_picture(lower, g.x_sat, ui::kLowerPanelY);
        }
        sats_[view_slot(window)].lose_overlays();  // the picture covers marker and hover
    }
    draw_satellite_credit(g);
    MapWindowView& v = views_[view_slot(window)];
    if (satellite && res_.tables != nullptr && session_) {
        try {
            const render::SatelliteMap sat(res_.tables->satellite);
            const render::Camera& cam = window_camera(window);
            sats_[view_slot(window)].draw(canvas_, sat, session_->map_data(),
                                          render::satellite_geometry(g.stage, {g.x_sat, 16}, g.wide_box), v,
                                          {cam.cell_x, cam.cell_y}, window_rect(window));
        } catch (const std::exception& e) {
            OA4_LOG_ERROR("app", "satellite of map window {} not drawn: {}", window, e.what());
        }
    }
    // 3df6:034e prints the movement index of window 1 in dual mode, of window 0 otherwise (1e19:0094(DS:0x0EAA)),
    // whichever panel is drawn. Window 2 (#187) has no original counterpart and prints its own.
    if (const formats::BitmapFont* font = desk_->resources().fonts.asc16l) {
        // Modern (#336): every panel shows its own view's index.
        const int shown = !settings_.extras.classic_canvas ? window : (window == 2 ? 2 : (dual_ ? 1 : 0));
        draw_movement_index(desk_->canvas(), *font, window_right_edge(shown), views_[view_slot(shown)].step);
    }
    if (pictures) {
        draw_picture_label(true, window);  // #125, #336: the BMP button shows the chosen format
    }
    if (pictures) {
        draw_overlay_button(true, window);  // #320, #327: the overlay icon on the square button (Modern)
    }
    if (pictures && window_ctx_) {
        // The TRAIN / BUS mark, the number grid and the info (stage >= 2) lie over the pictures.
        game_windows_.panel_redrawn(window_context(), window);
    }
}

namespace {

// Own 5x5 bold glyphs (two pixel stems like the Artdink strip's lettering), '#' = ink, pitch 6.
struct CreditGlyph {
    char ch;
    std::array<std::string_view, 5> rows;
};
constexpr std::array<CreditGlyph, 13> kCreditFont{{
    {'O', {".###.", "##.##", "##.##", "##.##", ".###."}},
    {'P', {"####.", "##.##", "####.", "##...", "##..."}},
    {'E', {"#####", "##...", "###..", "##...", "#####"}},
    {'N', {"##.##", "###.#", "#####", "#.###", "##.##"}},
    {'A', {".###.", "##.##", "#####", "##.##", "##.##"}},
    {'4', {"..##.", ".#.##", "#..##", "#####", "...##"}},
    {'B', {"####.", "##.##", "####.", "##.##", "####."}},
    {'Y', {"##.##", "##.##", ".###.", "..#..", "..#.."}},
    {'K', {"##.##", "##.#.", "###..", "##.#.", "##.##"}},
    {'J', {"..###", "...##", "...##", "##.##", ".###."}},
    {'.', {".....", ".....", ".....", "##...", "##..."}},
    {'T', {"#####", "..#..", "..#..", "..#..", "..#.."}},
    {' ', {".....", ".....", ".....", ".....", "....."}},
}};

}  // namespace

// Modern (#359, #394): the plain strip right of the stage 3 map has no lettering; it gets the credit in the look of the
// Artdink copyright of the medium stage (MENUSAT2: flat colour 0xF2, no emboss, bold 5 row lettering reading bottom to
// top, text x 86..90 and rows 7..136 of the 96 wide picture = x_sat + 64 more here), centred on those rows.
void GameApp::draw_satellite_credit(const PanelGeometry& g) {
    if (settings_.extras.classic_canvas || g.stage != 3) {
        return;
    }
    constexpr std::string_view kCredit = "OPENA4 BY KEJO.AT";
    constexpr std::int32_t kTextX = 150, kRowFirst = 7, kRowLast = 136, kCreditColour = 0xF2, kPitch = 6;
    const auto advance = [](char ch) { return ch == '.' ? 3 : ch == ' ' ? 4 : kPitch; };  // dot and space are narrow
    std::int32_t length = -1;
    for (const char ch : kCredit) {
        length += advance(ch);
    }
    std::int32_t bottom = 16 + kRowLast - (kRowLast - kRowFirst + 1 - length) / 2;
    for (const char ch : kCredit) {
        for (const CreditGlyph& glyph : kCreditFont) {
            if (glyph.ch != ch) {
                continue;
            }
            for (std::int32_t r = 0; r < 5; ++r) {
                for (std::int32_t c = 0; c < 5; ++c) {
                    if (glyph.rows[static_cast<std::size_t>(r)][static_cast<std::size_t>(c)] == '#') {
                        desk_->canvas().pixel(g.x_sat + kTextX + r, bottom - c, kCreditColour);
                    }
                }
            }
            break;
        }
        bottom -= advance(ch);
    }
}

void GameApp::move_marker(int window) {
    if (!desk_ || window >= map_views()) {
        return;
    }
    SatelliteView& sv = sats_[view_slot(window)];
    if (!sv.drawn()) {
        return;
    }
    const ui::CursorPause pause(*desk_);
    const MapWindowView& v = views_[view_slot(window)];
    const render::Camera& cam = window_camera(window);
    sv.move_marker(canvas_, {cam.cell_x, cam.cell_y}, v.sat_scroll, v.zoom, window_rect(window));
}

void GameApp::update_satellite_hover() {
    if (!desk_ || screen_ != Screen::map || fast_forward_) {
        return;
    }
    const render::Point cursor = desk_->input().position();
    // The rubber band (2844:0102) follows the cursor's motion: a resting cursor over the box (e.g. right after a
    // stage change or a click) shows no rectangle until it moves (capture panels/16); leaving the box erases it.
    const bool moved = !hover_cursor_ || *hover_cursor_ != cursor;
    hover_cursor_ = cursor;
    const world::SatelliteTables* tables = res_.tables != nullptr ? &res_.tables->satellite : nullptr;
    for (int w = 0; w < map_views(); ++w) {
        SatelliteView& sv = sats_[view_slot(w)];
        // 3df6:13c4: the map box (rows 23..143) and the scroll bar (145..152) each have a band (3df6:1a6a, 1d02).
        const bool inside = sv.drawn() && (render::satellite_in_box(sv.geometry(), cursor) ||
                                           (tables != nullptr && render::satellite_in_bar(sv.geometry(), cursor)));
        if ((!inside && !sv.hover_rect()) || (inside && !moved)) {
            continue;
        }
        const ui::CursorPause pause(*desk_);
        sv.hover(canvas_, inside ? std::optional<render::Point>{cursor} : std::nullopt, views_[view_slot(w)].zoom,
                 window_rect(w), tables);
    }
}

void GameApp::clear_satellite_hover() {
    if (!desk_) {
        return;
    }
    const ui::CursorPause pause(*desk_);
    for (SatelliteView& sv : sats_) {
        sv.clear_hover(canvas_);
    }
}

void GameApp::set_sat_scroll(int w, std::int32_t x) {
    SatelliteView& sv = sats_[view_slot(w)];
    MapWindowView& v = views_[view_slot(w)];
    if (!sv.drawn() || res_.tables == nullptr) {
        return;
    }
    const int scroll = render::satellite_scroll_at(sv.geometry(), res_.tables->satellite, x);
    if (scroll != v.sat_scroll) {  // 3df6:1d02: rows and marker anew
        v.sat_scroll = scroll;
        const ui::CursorPause pause(*desk_);
        sv.clear_hover(canvas_);
        draw_panel(w, false);
    }
}

void GameApp::update_bar_drag() {
    if (bar_drag_ < 0) {
        return;
    }
    if (!desk_->input().left_down() || modal_open() || bar_drag_ >= map_views()) {
        bar_drag_ = -1;
        return;
    }
    set_sat_scroll(bar_drag_, desk_->input().position().x);
}

// --- events -----------------------------------------------------------------------------------------------------

void GameApp::camera_changed(int window, bool marker) {
    render::Camera& cam = window_camera(window);
    cam = render::clamp_camera(cam, window == 0 ? bounds() : window_bounds(window));
    map_dirty_ = true;
    if (marker) {
        move_marker(window);
    }
}

int GameApp::bmp_window() const {
    if (!desk_ || settings_.extras.classic_canvas) {
        return 0;
    }
    const render::Point at = desk_->input().position();
    for (int w = 1; w < map_views(); ++w) {
        if (window_column(w).contains(at)) {
            return w;
        }
    }
    return 0;
}

void GameApp::export_screen_bmp(int window) {
    // 1177:0004 -> 4ccc:0324(window 29 at (440, 232), the rectangle (0, 0) 640 x 480): the whole screen as
    // <name>.BMP, written after window 29 is closed, so the picture is the screen without it (#124). The remake takes
    // the picture now (nothing moves while the window is open) and writes it into the export folder; a widescreen
    // canvas is written whole, window 29 keeps its place left of the panel's right column.
    const PanelGeometry g = panel_geometry(window);
    const render::Point at{std::max<std::int32_t>(0, g.column - kBmpWindowFromColumn), kBmpWindowY};
    auto picture = std::make_shared<render::Framebuffer8>();
    {
        const ui::CursorPause pause(*desk_);
        clear_satellite_hover();
        const bool hovered = desk_->hover().suspend(desk_->canvas());
        *picture = canvas_;
        desk_->hover().resume(desk_->canvas(), hovered);
    }
    const PaletteChoice pc = palette();
    const formats::Palette* screen = res_.palettes ? res_.palettes(pc.file, pc.bank) : nullptr;
    if (screen == nullptr) {
        OA4_LOG_WARN("app", "BMP export: no screen palette {} bank {}, the file gets a grey ramp", pc.file, pc.bank);
    }
    const formats::Palette pal = screen != nullptr ? *screen : formats::greyscale_palette();
    const std::filesystem::path dir = window_context().export_dir();
    OA4_LOG_DEBUG("app", "BMP button: window 29 at ({}, {}), picture {}x{}", at.x, at.y, picture->width(),
                  picture->height());
    // Modern (#125): the format of Optionen BILDFORMAT; Classic always writes the original's 8-bit BMP.
    const content::ImageFormat format =
        settings_.extras.classic_canvas ? content::ImageFormat::bmp : settings_.extras.picture_format;
    request_bmp_export({.name = "A4",
                        .write =
                            [picture, pal, dir, format](const std::string& name) {
                                const std::filesystem::path file =
                                    dir / (bmp_file_stem(name) + "." + std::string(content::format_label(format)));
                                if (format == content::ImageFormat::bmp) {
                                    return write_bmp(file, *picture, {0, 0, picture->width(), picture->height()}, pal);
                                }
                                render::Rgba32Image rgba;
                                render::to_rgba32(*picture, pal, rgba);
                                return content::write_picture(file, format, static_cast<std::uint32_t>(rgba.size.w),
                                                              static_cast<std::uint32_t>(rgba.size.h), rgba.bytes);
                            },
                        .at = at});
    window_context().open_window("bmp_export");
}

void GameApp::start_map_picture() {
    if (picture_job_) {
        OA4_LOG_INFO("app", "map picture: one is being written already ({} %), the click is ignored",
                     picture_job_->percent());
        return;
    }
    const std::filesystem::path dir = window_context().export_dir();
    const content::ImageFormat format = settings_.extras.picture_format;
    const std::shared_ptr<const MapRenderKit> kit = res_.painter != nullptr ? res_.painter->render_kit() : nullptr;
    if (!kit) {
        OA4_LOG_WARN("app", "map picture: this build's map painter offers no renderer kit; nothing written");
        queue_plain_message(fill_text(text(Text::picture_failed, language()), {"-"}));
        return;
    }
    const PaletteChoice pc = palette();
    const formats::Palette* screen = res_.palettes ? res_.palettes(pc.file, pc.bank) : nullptr;
    if (screen == nullptr) {
        OA4_LOG_WARN("app", "map picture: no screen palette {} bank {}, the file gets a grey ramp", pc.file, pc.bank);
    }
    PictureInput in{.kit = kit,
                    .map = session_->map_data(),
                    .palette = screen != nullptr ? *screen : formats::greyscale_palette(),
                    .hd = std::nullopt,
                    .reference = {},
                    .scale = 1,
                    .format = format,
                    .file = unique_picture_path(dir, picture_time_stamp(std::chrono::system_clock::now()), format)};
    if (res_.art != nullptr) {
        const std::int32_t k = render::full_map_scale(res_.art->sprite_scales());
        if (const render::HdSpriteSet* sprites = k > 1 ? res_.art->hd_sprites(k) : nullptr) {
            in.hd = *sprites;
            in.scale = k;
            in.reference = sprites->reference != nullptr ? *sprites->reference : in.palette;
        }
    }
    OA4_LOG_INFO("app", "map picture: {} at {}x{}", in.file.string(), in.scale, in.hd ? "HD art" : "original art");
    picture_job_ = std::make_unique<PictureJob>(std::move(in));
    draw_picture_label(true);
}

void GameApp::poll_map_picture() {
    if (!picture_job_) {
        return;
    }
    if (!picture_job_->finished()) {
        draw_picture_label();
        return;
    }
    const PictureResult r = picture_job_->take();
    picture_job_.reset();
    draw_picture_label();
    if (r.ok) {
        OA4_LOG_INFO("app", "map picture written: {} ({}x{})", r.file.string(), r.width, r.height);
        queue_plain_message(fill_text(text(Text::picture_saved, language()),
                                      {to_message_value(r.file.filename().string(), 30),
                                       to_message_value(r.file.parent_path().filename().string(), 20)}));
    } else {
        OA4_LOG_WARN("app", "map picture {} failed: {}", r.file.string(), r.error);
        queue_plain_message(fill_text(text(Text::picture_failed, language()), {to_message_value(r.error, 60)}));
    }
}

void GameApp::draw_picture_label(bool force, int only) {
    if (!desk_ || screen_ != Screen::map || settings_.extras.classic_canvas) {
        return;
    }
    const int shown = picture_job_ ? picture_job_->percent() : -1;
    if (shown == picture_percent_ && !force) {
        return;
    }
    picture_percent_ = shown;
    const formats::BitmapFont* font = desk_->resources().fonts.asc08l;
    if (font == nullptr) {
        return;
    }
    // The BMP box of a map window's panel (map_panel.cpp): column + 6..40 x 329..343, a bevelled grey button with the
    // picture's own black "BMP". It is covered by a flat patch of the button's grey (taken from the row's middle, left
    // of the lettering) and the label drawn over it. #336: every shown panel has the button; `only` limits a redraw
    // to one panel.
    const std::string label =
        shown >= 0 ? std::to_string(shown) + "%" : std::string(content::format_label(settings_.extras.picture_format));
    const auto width = static_cast<std::int32_t>(label.size()) * 9;
    const ui::CursorPause pause(*desk_);
    ui::Canvas& canvas = desk_->canvas();
    for (int w = 0; w < map_views(); ++w) {
        if (only >= 0 && only != w) {
            continue;
        }
        const std::int32_t x0 = panel_geometry(w).column + 6;
        const std::uint8_t ground = canvas.framebuffer().at({x0 + 3, 336});
        canvas.box(x0 + 3, 332, x0 + 33, 340, ground);  // up to the last column of the #364 "c"
        const std::int32_t text_x = x0 + 3 + (29 - width) / 2;
        ui::draw_text8(canvas, *font, to_small_text(label), text_x, 333, ui::colour::black);
        if (shown < 0 && picture_mode(settings_.extras) == PictureMode::classic_bmp) {
            // #364 variant B: a 3x4 "c" in the button's bottom right corner, 1 px right of the "BMP" (3 letters x 9).
            const std::int32_t cx = text_x + width;  // 9 px advance per letter: its last column is blank, so 1 px gap
            static constexpr std::array<std::string_view, 4> kC{".XX", "X..", "X..", ".XX"};
            for (std::int32_t r = 0; r < 4; ++r) {
                for (std::int32_t i = 0; i < 3; ++i) {
                    if (kC[static_cast<std::size_t>(r)][static_cast<std::size_t>(i)] == 'X') {
                        canvas.box(cx + i, 336 + r, cx + i, 336 + r, ui::colour::black);
                    }
                }
            }
        }
    }
}

bool GameApp::right_click_on_picture_button() {
    auto& in = desk_->input();
    if (settings_.extras.classic_canvas || !in.right_pressed_pending() || in.left_down()) {
        return false;
    }
    const render::Point at = in.position();
    for (int w = 0; w < map_views(); ++w) {
        const std::int32_t x0 = panel_geometry(w).column + 6;  // the BMP box, map_panel.cpp
        if (at.x >= x0 && at.x <= x0 + 34 && at.y >= 329 && at.y <= 343) {
            in.consume_right_click();
            return true;
        }
    }
    return false;
}

void GameApp::cycle_picture_mode() {
    // #364: a right click on the BMP button steps BMP (CLASSIC) -> BMP -> PNG -> JPG -> ...; stored like Optionen.
    const int next = (static_cast<int>(picture_mode(settings_.extras)) + 1) % kPictureModes;
    set_picture_mode(settings_.extras, static_cast<PictureMode>(next));
    OA4_LOG_INFO("app", "picture button: right click, mode {}", next);
    settings_changed();
}

bool GameApp::tool_panel_accepts(std::uint16_t code) const {
    if (screen_ != Screen::map || !session_) {
        return false;
    }
    if (code == ::oa4::app::code::overlay) {
        return overlay_allowed();  // the overlay needs no tool: it only changes what the map shows
    }
    if (game_windows_.panel_reports(code)) {
        return true;
    }
    const std::optional<PanelAction> a = decode_panel_event(code, dual_, triple_);
    using K = PanelAction::Kind;
    // Verified in the original (#246): everything but the hourglass (and BMP, which has no decoded event) runs.
    return a && !(a->kind == K::button && a->arg == panel::fast);
}

void GameApp::tool_panel_event(std::uint16_t code) {
    if (!tool_panel_accepts(code)) {
        return;
    }
    if (!game_windows_.offer_panel(window_context(), code)) {
        static_cast<void>(panel_event(code));
    }
}

bool GameApp::panel_event(std::uint16_t code) {
    if (code == ::oa4::app::code::overlay) {
        cycle_overlay(overlay_view());  // #261, #354: Modern only; no effect (and no event from the table) in Classic
        return true;
    }
    if (code == panel::bmp && screen_ == Screen::map && session_ && desk_) {
        // Window 0's BMP box only (window 1's is disabled). BESSERE BILDER: the whole map in the background; else
        // the original's name window and the screen, in the chosen format.
        if (settings_.extras.better_pictures && !settings_.extras.classic_canvas) {
            start_map_picture();
        } else {
            export_screen_bmp(bmp_window());
        }
        return true;
    }
    const std::optional<PanelAction> a = decode_panel_event(code, dual_, triple_);
    if (!a || screen_ != Screen::map || !session_) {
        return false;
    }
    const int w = a->window;
    MapWindowView& v = views_[view_slot(w)];
    OA4_LOG_DEBUG("app", "right panel event {:#x}: window {} kind {} arg {}", code, w, static_cast<int>(a->kind),
                  a->arg);
    switch (a->kind) {
        case PanelAction::Kind::stage:
            if (apply_stage_event(v, static_cast<std::uint16_t>(a->arg))) {
                OA4_LOG_INFO("app", "satellite of map window {}: stage {}", w, v.stage);
                clear_satellite_hover();
                if (w == 0) {
                    full_redraw_ = true;  // 3df6:0096(0, 3): panel, satellite, view bounds and map
                } else {
                    redraw_dual_panel();  // 3df6:0096(1, 3): only window 1's panel and the views
                }
            }
            return true;
        case PanelAction::Kind::button:
            switch (a->arg) {
                case panel::display:
                case panel::rotate:
                case panel::level: {
                    panel_window_ = w;
                    const char* name = a->arg == panel::display
                                           ? "display_mode"
                                           : (a->arg == panel::rotate ? "view_rotate" : "view_level");
                    if (const WindowEntry* e = find_window(name)) {
                        clear_satellite_hover();
                        open_registered(*e);
                    }
                    return true;
                }
                case panel::codes:
                    if (const WindowEntry* e = find_window("online_codes")) {
                        clear_satellite_hover();
                        open_registered(*e);
                    }
                    return true;
                case panel::dual_on:
                    if (!settings_.extras.classic_canvas) {
                        set_dual(!dual_);  // #321: TEILEN toggles; in the main view it removes every other view
                    } else if (!dual_) {
                        set_dual(true);
                    }
                    return true;
                case panel::dual_off:
                    if (!settings_.extras.classic_canvas) {
                        open_overlay_menu(0);  // #320: the square button is the overlay button in every state
                    } else if (triple_) {
                        close_view(2);  // #187: window 0's [] closes the leftmost view
                    } else if (dual_) {
                        set_dual(false);
                    }
                    return true;
                case panel::fast:
                    if (fast_forward_) {
                        raise_turbo();  // Modern (#204); Classic polls no button while it runs
                    } else {
                        start_fast_forward();
                    }
                    return true;
                default:
                    return true;
            }
        case PanelAction::Kind::split:
            if (!settings_.extras.classic_canvas) {
                // Modern (#321, #320): the square button (0xD0) is the overlay button. The split button (0xCF)
                // toggles: with three views it removes the third; else where three views fit it opens the third
                // (#187); else it moves the panel one step left like the original (it can also be dragged, #127).
                if (a->arg > 0) {
                    open_overlay_menu(w);
                } else if (triple_) {
                    close_view(2);
                } else if (w == 1 && triple_layout()) {
                    open_third_view();
                } else {
                    set_wide_split(panel_geometry(1).x_sat - kSplitStep);
                }
                return true;
            }
            // 1177:0bb4: DS:0x0EA6 +- 32 within 320..448, then window 1's panel and both views anew. At the limits
            // nothing changes (so the [] button 0xD0 does nothing at 448, ui.md 4.4.2).
            split_ = std::clamp(split_ + a->arg * kSplitStep, kSplitMin, kSplitMax);
            OA4_LOG_INFO("app", "dual view split at x {}", split_);
            clear_satellite_hover();
            redraw_dual_panel();
            return true;
        case PanelAction::Kind::sat_map: {
            const SatelliteView& sv = sats_[static_cast<std::size_t>(w)];
            if (!sv.drawn()) {
                return true;
            }
            const int z = v.zoom == 2 ? 2 : 1;
            int adjust = 0;
            if (const std::optional<std::int32_t> shift = column_shift(w)) {
                adjust = z * (*shift / 32);  // DS:0x9B72 / 32
            }
            const render::Point c = render::satellite_click_camera(
                sv.geometry(), v.sat_scroll, desk_->input().position(), window_rect(w), z, adjust);
            render::Camera& cam = window_camera(w);
            cam.cell_x = c.x;
            cam.cell_y = c.y;
            cam.offset = {};
            camera_changed(w, true);
            OA4_LOG_DEBUG("app", "satellite click: window {} camera ({}, {})", w, cam.cell_x, cam.cell_y);
            return true;
        }
        case PanelAction::Kind::sat_bar: {
            SatelliteView& sv = sats_[static_cast<std::size_t>(w)];
            if (!sv.drawn() || res_.tables == nullptr) {
                return true;
            }
            set_sat_scroll(w, desk_->input().position().x);
            // Remake extra (#129): the thumb follows the pointer while the button stays down; Classic only clicks.
            if (!settings_.extras.classic_canvas && desk_->input().left_down()) {
                bar_drag_ = w;
            }
            return true;
        }
        case PanelAction::Kind::pad:
            if (w == 0) {
                static_cast<void>(scroller_.scroll_code(camera_, static_cast<std::uint16_t>(a->arg), bounds()));
            } else if (const std::optional<render::ScrollDir> dir =
                           render::scroll_dir_from_code(static_cast<std::uint16_t>(a->arg))) {
                v.camera = render::scroll_cells(v.camera, *dir, v.step, window_bounds(w));
            }
            camera_changed(w, true);  // 1e19:0104, then the marker (3df6:1e36, 2844:05be, 3df6:1092)
            return true;
        case PanelAction::Kind::step:
            if (apply_step_event(v, a->arg) && desk_) {
                if (w == 0) {
                    apply_scroll_options();
                }
                if (const formats::BitmapFont* font = desk_->resources().fonts.asc16l) {
                    const ui::CursorPause pause(*desk_);
                    const bool hovered = desk_->hover().suspend(desk_->canvas());
                    draw_movement_index(desk_->canvas(), *font, window_right_edge(w), v.step);
                    desk_->hover().resume(desk_->canvas(), hovered);
                }
            } else if (w == 0) {
                apply_scroll_options();
            }
            return true;
    }
    return false;
}

void GameApp::set_view_settings(int window, const WindowContext::MapViewSettings& s) {
    MapWindowView& v = views_[view_slot(window)];
    const bool zoom_changed = (s.zoom == 2 ? 2 : 1) != v.zoom;
    const bool changed = zoom_changed || s.rotated != v.rotated || s.level != v.level;
    if (!changed) {
        return;
    }
    OA4_LOG_INFO("app", "map window {}: zoom {} -> {}, 180 degrees {} -> {}, level {} -> {}", window, v.zoom, s.zoom,
                 v.rotated, s.rotated, v.level, s.level);
    v.zoom = s.zoom == 2 ? 2 : 1;
    v.rotated = s.rotated;
    v.level = std::clamp(s.level, 0, 15);
    if (window == 0) {
        zoom_level_ = {.zoom = v.zoom, .magnify = 1};
        scroller_.set_magnify(1);
    }
    render::Camera& cam = window_camera(window);
    cam = render::clamp_camera(cam, window == 0 ? bounds() : window_bounds(window));
    if (zoom_changed) {
        move_marker(window);  // 1177:0958: the marker first, then 1e19:0104 with 0x35
    }
    sync_view_level();
    redraw_map_view();  // the window's code redraws at once (the window above is drawn again by its owner)
}

void GameApp::shot_view(std::string_view text) {
    std::vector<std::string> parts;
    for (std::size_t at = 0; at <= text.size();) {
        const std::size_t end = std::min(text.find(',', at), text.size());
        parts.emplace_back(text.substr(at, end - at));
        at = end + 1;
    }
    const auto number = [](const std::string& s, int& out) {
        const auto r = std::from_chars(s.data(), s.data() + s.size(), out);
        return r.ec == std::errc{} && r.ptr == s.data() + s.size();
    };
    int x = 0;
    int y = 0;
    if (parts.size() < 2 || !number(parts[0], x) || !number(parts[1], y)) {
        OA4_LOG_ERROR("app", "--view expects x,y[,zoom[,level]], got '{}'", text);
        return;
    }
    ui::MapZoom zoom = zoom_level_;
    if (parts.size() > 2 && !parts[2].empty()) {
        zoom = parts[2] == "half" ? ui::MapZoom{.zoom = 2, .magnify = 1}
               : parts[2] == "2x" ? ui::MapZoom{.zoom = 1, .magnify = 2}
               : parts[2] == "3x" ? ui::MapZoom{.zoom = 1, .magnify = 3}
                                  : ui::MapZoom{.zoom = 1, .magnify = 1};
    }
    int level = views_[0].level;
    if (parts.size() > 3 && !number(parts[3], level)) {
        OA4_LOG_ERROR("app", "--view: bad level '{}'", parts[3]);
        return;
    }
    set_zoom_level(zoom, {0, 0});
    set_view_settings(0, {.zoom = zoom.zoom, .rotated = views_[0].rotated, .level = level});
    if (parts.size() > 4 && parts[4] == "dual") {
        set_dual(true);
        views_[1].camera = render::clamp_camera({.cell_x = x, .cell_y = y}, window_bounds(1));
    }
    camera_ = render::clamp_camera({.cell_x = x, .cell_y = y}, bounds());
    map_dirty_ = true;
    full_redraw_ = true;
}

void GameApp::set_dual(bool on) {
    OA4_LOG_INFO("app", "dual view {}", on ? "on" : "off");
    clear_satellite_hover();
    dual_ = on;
    pick_ = 1;  // the original's active window; Modern then follows the mouse (#187)
    const bool had_third = std::exchange(triple_, false);
    if (on) {
        // 1177:0c38: window 1 starts with window 0's camera, zoom and level (its stage and scroll are kept).
        views_[1].camera = camera_;
        views_[1].zoom = views_[0].zoom;
        views_[1].level = views_[0].level;
        views_[1].rotated = false;
        overlays_[1] = overlays_[0];  // #354: the new view starts with the overlay of the one it splits off
        zoom_level_.magnify = 1;      // remake extra: no magnified map in the dual view
        scroller_.set_magnify(1);
        redraw_dual_panel();  // 3df6:0096(1, 3): window 0's panel stays as it is
        return;
    }
    // 3df6:0096(0, 2): no panel is drawn, the views are (window 0 now covers window 1's place); the strip of window
    // 1's panel under an open Umsatz bar becomes bar again (4e91:0000 mode 2).
    relayout_map_windows();
    redraw_map_view();
    move_marker(0);
    if (window_ctx_) {
        game_windows_.panel_redrawn(window_context(), 1);  // window 1's vehicle grid leaves the hit tables
        if (had_third) {
            game_windows_.panel_redrawn(window_context(), 2);
        }
        game_windows_.layout_changed(window_context());
    }
}

void GameApp::open_third_view() {
    // Like 1177:0c38 for window 1: the new view starts with the camera, zoom and level of the view it splits off
    // (window 1); its panel keeps its own stage and scroll.
    OA4_LOG_INFO("app", "third map view on (#187)");
    clear_satellite_hover();
    triple_ = true;
    views_[2].camera = views_[1].camera;
    views_[2].zoom = views_[1].zoom;
    views_[2].level = views_[1].level;
    views_[2].rotated = false;
    overlays_[2] = overlays_[1];
    sats_[2] = {};
    redraw_dual_panel();
    if (window_ctx_) {
        game_windows_.layout_changed(window_context());
    }
}

void GameApp::close_view(int window) {
    if (!triple_) {
        if (dual_) {
            set_dual(false);
        }
        return;
    }
    OA4_LOG_INFO("app", "third map view off: window {} closes (#187)", window);
    clear_satellite_hover();
    if (window == 1) {
        views_[1] = views_[2];  // window 2 takes window 1's place, view and panel
        overlays_[1] = overlays_[2];
        sats_[1] = {};
    }
    triple_ = false;
    sats_[2] = {};
    redraw_dual_panel();
    if (window_ctx_) {
        game_windows_.panel_redrawn(window_context(), 2);  // window 2's vehicle grid leaves the hit tables
        game_windows_.layout_changed(window_context());
    }
}

bool GameApp::fit_third_view() {
    if (!triple_ || triple_layout()) {
        return false;
    }
    // The leftmost views stay (#187): window 1 moves into window 0, window 2 into window 1.
    OA4_LOG_INFO("app", "three map views no longer fit ({} pixels for the map views): the rightmost closes",
                 layout_.satellite_x - kViewLeft);
    triple_ = false;
    camera_ = views_[1].camera;
    const int step0 = views_[0].step;
    views_[0] = views_[1];
    views_[0].step = step0;  // the movement index stays with window 0's scrolling options
    views_[1] = views_[2];
    overlays_[0] = overlays_[1];
    overlays_[1] = overlays_[2];
    zoom_level_ = {.zoom = views_[0].zoom, .magnify = 1};
    scroller_.set_magnify(1);
    sats_ = {};
    layout_ = compute_layout();  // window 0's panel stage may have changed
    return true;
}

ui::MapScreenLayout GameApp::compute_layout() const {
    ui::MapScreenLayout l = ui::compute_map_screen_layout(canvas_.size(), views_[0].stage);
    if (view_cut_ > 0 && l.map_view.y + l.map_view.h <= l.bottom_row.y) {
        l.map_view.h = std::max<std::int32_t>(0, l.map_view.h - view_cut_);
    }
    return l;
}

void GameApp::view_bounds_changed() {
    const std::int32_t cut = game_windows_.map_view_cut();
    if (cut == view_cut_) {
        map_dirty_ = screen_ == Screen::map;  // a modal window over the view: drawn again when it closes
        return;
    }
    const bool grew = cut < view_cut_;
    OA4_LOG_DEBUG("app", "map view bottom {} -> {} (Umsatz bar)", 448 - view_cut_, 448 - cut);
    view_cut_ = cut;
    if (screen_ != Screen::map || !desk_ || full_redraw_) {
        return;  // the next full redraw lays the screen out with the new cut
    }
    const render::Camera before0 = camera_;
    const render::Camera before1 = views_[1].camera;
    const render::Camera before2 = views_[2].camera;
    clear_satellite_hover();
    relayout_map_windows();  // 3df6:1ef0 with the clamps of 1e19:0248
    if (grew) {
        // 4e91:038a: window 1's panel (3df6:034e(1), its satellite box stays empty) and the map (152e:0000).
        if (dual_) {
            draw_panel(1, true, false);
        }
        if (triple_) {
            draw_panel(2, true, false);
        }
        map_dirty_ = true;
    } else if (camera_ != before0 || views_[1].camera != before1 || views_[2].camera != before2) {
        map_dirty_ = true;
    }
    // 1177:07d0: after a bottom-bar event both markers follow the new view height (verified: COMO, bar stages 1 and
    // 3, closed again).
    move_marker(0);
    move_marker(1);
    move_marker(2);
}

render::MapViewport GameApp::pick_viewport() const noexcept {
    const int w = pick_window();
    return w == 0 ? map_viewport() : window_viewport(w);
}

std::optional<int> GameApp::view_at(render::Point at) const noexcept {
    if (layout_.bottom_row.contains(at)) {
        return std::nullopt;  // the bar lies over the views' bottom rows
    }
    for (int w = 0; w < map_views(); ++w) {
        if (window_rect(w).contains(at)) {
            return w;
        }
    }
    return std::nullopt;
}

void GameApp::update_pick_view() {
    if (!dual_ || settings_.extras.classic_canvas || !desk_ || fast_forward_) {
        return;
    }
    if (modal_open() && !game_windows_.top_follows_pick_view()) {
        return;  // a window has the input; a map tool follows the mouse from view to view
    }
    const ui::InputRouter& in = desk_->input();
    if ((in.left_down() && !in.left_pressed_pending()) || scroller_.dragging()) {
        return;  // a drag stays in the view it started in
    }
    const std::optional<int> w = view_at(in.position());
    if (!w || *w == pick_window()) {
        return;
    }
    OA4_LOG_DEBUG("app", "map view {} under the mouse: clicks and tools pick there (#187)", *w);
    pick_ = *w;
    if (window_ctx_) {
        game_windows_.pick_view_changed(window_context());
    }
}

void GameApp::wheel_view(int window, float dx, float dy, bool shift, render::Point at) {
    MapWindowView& v = views_[view_slot(window)];
    render::Camera& cam = window_camera(window);
    const render::Camera before = cam;
    if (settings_.extras.wheel == WheelMode::zoom) {
        const int notches = ui::take_wheel_notches(zoom_rest_, dy);
        const ui::MapZoom old{.zoom = v.zoom, .magnify = 1};
        const ui::MapZoom level = ui::step_map_zoom(old, notches, 1);  // the split views have no magnifier
        if (level == old) {
            return;
        }
        OA4_LOG_DEBUG("app", "map window {}: wheel zoom {} -> {}", window, v.zoom, level.zoom);
        v.zoom = level.zoom;
        if (window == 0) {
            zoom_level_ = level;
        }
        // Around the mouse; every view draws from x 32 (window_viewport).
        const render::Rect r = window_rect(window);
        cam = ui::zoom_camera(cam, {at.x - kViewLeft, at.y - r.y}, old, level, window_bounds(window),
                              settings_.extras.smooth_scrolling);
        map_dirty_ = true;
        move_marker(window);
        return;
    }
    if (scroller_.wheel(cam, dx, dy, shift, window_bounds(window)) || cam != before) {
        map_dirty_ = true;
        move_marker(window);
    }
}

void GameApp::relayout_map_windows() {
    layout_ = compute_layout();
    if (fit_third_view()) {
        full_redraw_ = true;  // #187: window 0's panel and view changed too
    }
    if (dual_) {
        layout_.map_view = window_rect(0);
        views_[1].camera = render::clamp_camera(views_[1].camera, window_bounds(1));
    }
    if (triple_) {
        views_[2].camera = render::clamp_camera(views_[2].camera, window_bounds(2));
    }
    camera_ = render::clamp_camera(camera_, bounds());
    map_hits_ = map_tables();
}

void GameApp::redraw_dual_panel() {
    if (!desk_) {
        full_redraw_ = true;
        return;
    }
    relayout_map_windows();
    draw_panel(1, true);
    if (triple_) {
        draw_panel(2, true);
    }
    redraw_map_view();
    move_marker(0);  // window 0's rectangle changed with the split (1177:0c10)
}

render::Rect GameApp::window_column(int window) const noexcept {
    if (window < 1 || window >= map_views()) {
        return {};
    }
    const PanelGeometry g = panel_geometry(window);
    const std::int32_t top = ui::kTopBarHeight;
    return {g.x_sat, top, window_right_edge(window) - g.x_sat, layout_.screen.h - top};
}

void GameApp::redraw_bar_over(render::Rect area) {
    const render::Rect part = render::intersect(area, layout_.bottom_row);
    if (!desk_ || part.empty()) {
        return;
    }
    ui::Canvas& canvas = desk_->canvas();
    const ui::ClipRect before = canvas.clip();
    canvas.set_clip({part.x, part.y, part.x + part.w - 1, part.y + part.h - 1});
    ui::draw_bottom_bar(*desk_, layout_);
    canvas.set_clip(before);
}

bool GameApp::split_drag(std::span<const ui::HitTable* const> tables) {
    ui::InputRouter& in = desk_->input();
    if (split_drag_) {
        if (!dual_ || !in.left_down()) {
            split_drag_ = false;
            OA4_LOG_DEBUG("app", "dual view: panel drag ended at split {}", split());
            return false;
        }
        set_wide_split(in.position().x - split_grab_);
        return true;
    }
    if (!dual_ || triple_ || settings_.extras.classic_canvas || !in.left_pressed_pending() || !in.left_down()) {
        return false;  // #187: three views have fixed places
    }
    // #127: a press on an empty part of window 1's panel column (no button, box or grid there) grabs the column.
    const render::Point p = in.position();
    const PanelGeometry g = panel_geometry(1);
    const render::Rect column{g.x_sat, layout_.map_view.y, split() - g.x_sat,
                              layout_.bottom_row.y - layout_.map_view.y};
    if (!column.contains(p) || ui::hit_test(tables, p, {0, 0})) {
        return false;
    }
    split_drag_ = true;
    split_grab_ = p.x - g.x_sat;
    OA4_LOG_DEBUG("app", "dual view: panel drag from x {}", p.x);
    return true;
}

void GameApp::start_fast_forward() {
    if (fast_forward_ || !session_) {
        return;
    }
    fast_forward_ = true;
    turbo_step_ = 0;
    fast_forward_speed_ = settings_.speed;
    static_cast<void>(window_context().issue(sim::cmd::SetFastForward{.on = 1}));
    settings_.speed = kFastForwardSpeed;  // 1177:0e0e: DS:0x0EC8 = speed + 1, speed 80
    OA4_LOG_INFO("app", "SCHNELLGANG on (speed {} -> {})", fast_forward_speed_, settings_.speed);
    clear_satellite_hover();
    if (const WindowEntry* e = find_window("fast_forward_banner")) {
        open_registered(*e);
    }
    if (desk_) {
        desk_->hide_cursor();  // hidden for the whole phase in Classic and Modern (#356); a click still raises (#337)
    }
}

void GameApp::raise_turbo() {
    if (!fast_forward_ || settings_.extras.classic_canvas) {
        return;  // Classic: the original polls no button while SCHNELLGANG runs
    }
    const int next = next_turbo_step(turbo_step_);
    if (next == turbo_step_) {
        OA4_LOG_DEBUG("app", "SCHNELLGANG: already at {}", turbo_label(turbo_step_));
        return;
    }
    turbo_step_ = next;
    OA4_LOG_DEBUG("app", "SCHNELLGANG: time multiplier {} ({} tenths)", turbo_label(turbo_step_),
                  turbo_tenths(turbo_step_));
    if (const WindowEntry* e = find_window("fast_forward_banner")) {
        open_registered(*e);  // the open banner is retriggered: it shows the new multiplier
    }
}

ui::HitTable GameApp::fast_forward_hits() const {
    ui::HitTable t;
    if (settings_.extras.classic_canvas) {
        t.push_back(ui::HitEntry{});
        return t;
    }
    for (const ui::HitTable& table : map_hits_) {
        for (const ui::HitEntry& e : table) {
            if (e.kind == ui::kHitEnd) {
                break;
            }
            if (e.kind != ui::kHitAbsolute && e.kind != ui::kHitOffset) {
                continue;
            }
            const std::optional<PanelAction> a = decode_panel_event(static_cast<std::uint16_t>(e.id), dual_, triple_);
            if (a && a->kind == PanelAction::Kind::button && a->arg == panel::fast) {
                t.push_back(e);
            }
        }
    }
    t.push_back(ui::HitEntry{});
    return t;
}

void GameApp::end_fast_forward() {
    if (!fast_forward_) {
        return;
    }
    fast_forward_ = false;
    turbo_step_ = 0;
    settings_.speed = fast_forward_speed_;
    if (session_ && session_->state().fast_forward) {
        static_cast<void>(window_context().issue(sim::cmd::SetFastForward{.on = 0}));
    }
    OA4_LOG_INFO("app", "SCHNELLGANG off (speed {})", settings_.speed);
    if (desk_ && window_ctx_) {
        game_windows_.close(window_context(), "fast_forward_banner");
        desk_->show_cursor();
    }
    map_dirty_ = true;  // main loop image 0x1947: both map windows are drawn again
}

void GameApp::sync_view_level() {
    if (!session_) {
        return;
    }
    // City growth reads the level of the active window (5c31:0326: window 1 in dual mode); only below 3 it matters,
    // so the command is sent only when the effective value changes (journals of untouched games stay the same).
    const int level = views_[dual_ ? 1 : 0].level;
    const int effective = level < 3 ? level : 3;
    const int current = synced_view_level_ < 0 ? 3 : (synced_view_level_ < 3 ? synced_view_level_ : 3);
    if (effective != current) {
        static_cast<void>(window_context().issue(sim::cmd::SetViewLevel{.level = level}));
    }
    synced_view_level_ = level;
}

void GameApp::store_view_state() {
    if (!session_) {
        return;
    }
    session_->set_view(camera_);
    GameSession::MapWindows m;
    std::copy_n(views_.begin(), m.views.size(), m.views.begin());
    m.views[0].camera = camera_;
    m.dual = dual_;
    // The Classic value; the Modern panel position and the third view (#187) are remembered for the session only
    // (AV.DAT has the original's two windows).
    m.split = split_;
    session_->set_map_windows(m);
    session_->set_tool_choices(tools::building_choices());
}

}  // namespace oa4::app
