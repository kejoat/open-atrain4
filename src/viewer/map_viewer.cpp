#include "map_viewer.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <optional>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

#include "data_set.hpp"
#include "game_ui.hpp"
#include "oa4/core/log.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/formats/palette.hpp"
#include "oa4/formats/png.hpp"
#include "oa4/platform/events.hpp"
#include "oa4/platform/frame_pacer.hpp"
#include "oa4/render/camera.hpp"
#include "oa4/render/framebuffer.hpp"
#include "oa4/render/map_palette.hpp"
#include "oa4/render/map_view.hpp"
#include "oa4/render/satellite.hpp"
#include "oa4/render/scaling.hpp"
#include "oa4/ui/clock.hpp"
#include "oa4/ui/cursor.hpp"
#include "oa4/ui/desktop.hpp"
#include "oa4/ui/map_frame.hpp"
#include "oa4/ui/map_layout.hpp"
#include "oa4/ui/map_scroll.hpp"
#include "oa4/world/exe_tables.hpp"
#include "oa4/world/map_data.hpp"

namespace oa4::viewer {
namespace {

using render::Point;

constexpr platform::Keycode kF1 = 0x4000003A;
constexpr platform::Keycode kF2 = 0x4000003B;
constexpr platform::Keycode kF3 = 0x4000003C;
constexpr platform::Keycode kF5 = 0x4000003E;
constexpr platform::Keycode kF6 = 0x4000003F;
constexpr platform::Keycode kF7 = 0x40000040;
constexpr platform::Keycode kF8 = 0x40000041;
constexpr platform::Keycode kF9 = 0x40000042;
constexpr int kPollsPerFrame = 8;  // the UI poll consumes one key per call

// AV.DAT fields (docs/spec/formats/saves.md section 4).
constexpr std::size_t kAvWeekday = 0x10;
constexpr std::size_t kAvWindow0X = 0x3E;
constexpr std::size_t kAvWindow0Y = 0x42;
constexpr std::size_t kAvSatelliteStage0 = 0x6C;

// Right panel boxes (ui.md 4.4, inclusive, y absolute): x relative to x_sat, or to the right 48-pixel column (pad).
struct PanelBox {
    std::int32_t x0, x1, y0, y1;
    std::uint16_t code;
    bool right_column;  // origin 592 in the Classic screen = canvas width - 48
};
constexpr std::array<PanelBox, 13> kPanelBoxes{{
    {2, 16, 22, 44, 0x93, false},    // satellite smaller
    {2, 16, 45, 130, 0x94, false},   // "SATELLIT" label: stage 1 <-> last stage
    {2, 16, 131, 153, 0x95, false},  // satellite larger
    {7, 16, 184, 206, 0x37, true},   // pad: up-left, up, up-right
    {19, 28, 184, 206, 0x38, true},
    {32, 41, 184, 206, 0x39, true},
    {7, 16, 209, 230, 0x34, true},  // left, right (the centre has no box)
    {32, 41, 209, 230, 0x36, true},
    {7, 16, 233, 253, 0x31, true},  // down-left, down, down-right
    {19, 28, 233, 253, 0x32, true},
    {32, 41, 233, 253, 0x33, true},
    {6, 21, 280, 294, 0xE6, true},   // movement index +
    {25, 40, 280, 294, 0xE7, true},  // movement index -
}};
constexpr std::int32_t kRightColumn = 48;

std::optional<std::uint16_t> av_word(const world::MapData& map, std::size_t offset) {
    const auto& av = map.files().av;
    if (offset + 1 >= av.size()) {
        return std::nullopt;
    }
    return static_cast<std::uint16_t>(av[offset] | (av[offset + 1] << 8U));
}

std::vector<std::uint8_t> read_all(const std::filesystem::path& path) {
    const formats::FileSource source(path);
    return source.read_vector(0, static_cast<std::size_t>(source.size()));
}

std::optional<render::ScrollDir> arrow_direction(ui::Key key) {
    switch (key) {
        case ui::Key::up:
            return render::ScrollDir::up;
        case ui::Key::down:
            return render::ScrollDir::down;
        case ui::Key::left:
            return render::ScrollDir::left;
        case ui::Key::right:
            return render::ScrollDir::right;
        case ui::Key::home:
            return render::ScrollDir::up_left;
        case ui::Key::page_up:
            return render::ScrollDir::up_right;
        case ui::Key::end:
            return render::ScrollDir::down_left;
        case ui::Key::page_down:
            return render::ScrollDir::down_right;
        default:
            return std::nullopt;
    }
}

class MapScreen {
public:
    explicit MapScreen(const MapViewerOptions& options)
        : game_dir_(options.game.empty() ? options.exe.parent_path() : options.game),
          map_(world::MapData::load(options.map)),
          graphics_(render::MapGraphics::load(game_dir_)),
          tables_(world::read_exe_tables(formats::FileSource(options.exe))),
          renderer_(graphics_, tables_),
          satellite_(tables_.satellite),
          data_(DataSet::scan(game_dir_)),
          ui_data_(data_) {
        const std::vector<std::uint8_t> exe = read_all(options.exe);
        cursor_image_ = ui::read_cursor_from_exe(exe);
        clock_names_ = ui::read_clock_names_from_exe(exe);

        const world::MapInfo info = map_.info();
        name_ = info.name;
        frame_.time = {.weekday = av_word(map_, kAvWeekday).value_or(0) % 7,
                       .day = info.day,
                       .month = info.month,
                       .year = info.year,
                       .hour = options.hour.value_or(info.hour) % 24};
        const int stage = av_word(map_, kAvSatelliteStage0).value_or(3);
        frame_.satellite_stage = stage >= 1 && stage <= 3 ? stage : 3;
        if (options.cell) {
            camera_ = {.cell_x = options.cell->x, .cell_y = options.cell->y};
        } else {
            camera_ = {.cell_x = av_word(map_, kAvWindow0X).value_or(0),
                       .cell_y = av_word(map_, kAvWindow0Y).value_or(0)};
        }
        marker_camera_ = camera_;
        zoom_ = options.zoom == 2 ? 2 : 1;
        cut_ = std::clamp(options.cut, 0, 15);
        rotated_ = options.rotated;
        view_state_.mesh = options.mesh == 0 ? 0 : 4;
        classic_ = options.classic;
        shot_ = options.shot;
        set_extras(options.extras);
        OA4_LOG_INFO("viewer", "map '{}' from {}: date {}-{}-{} {}:00, view at cell ({}, {}), satellite stage {}",
                     name_, options.map.string(), info.year, info.month, info.day, frame_.time.hour, camera_.cell_x,
                     camera_.cell_y, frame_.satellite_stage);
    }

    std::uint64_t run(platform::Window& window, std::uint64_t max_frames, std::int32_t fps) {
        window.set_title("OpenA4 viewer - map " + name_);
        platform::FramePacer pacer(fps);
        render::Rgba32Image rgba;
        std::uint64_t frame = 0;
        auto last = std::chrono::steady_clock::now();
        while (running_) {
            settings_.mode = classic_ ? render::AspectMode::fixed : render::AspectMode::native;
            where_ = render::compute_presentation(window.pixel_size(), settings_);
            where_.curvature = window.effect_status().curvature;  // the mouse maps through the same warp (#442)
            ensure_canvas();
            while (auto event = window.poll_event()) {
                handle(*event, window);
            }
            for (int i = 0; i < kPollsPerFrame; ++i) {
                const ui::PollResult r = desk_->poll({});
                if (r.map_scroll) {
                    // Keyboard path (ui.md 4.2 step 5): the satellite marker is not moved.
                    dirty_ |= scroller_.scroll_code(camera_, *r.map_scroll, bounds());
                }
                if (r.code >= 0x31 && r.code <= 0x39) {
                    panel_event(r.code);  // the digit keys go through the panel handler like the pad
                }
            }
            const auto now = std::chrono::steady_clock::now();
            const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - last).count();
            last = now;
            dirty_ |=
                scroller_.update(camera_, elapsed, desk_->input().position(), mouse_inside_, canvas_.size(), bounds());
            if (dirty_) {
                redraw();
            }
            window.set_system_cursor_visible(window.ui_wants_mouse() || !mouse_inside_);
            if (!shot_.empty()) {
                render::to_rgba32(canvas_, palette(), rgba);
                write_shot(rgba);
            }
            window.begin_ui_frame();
            if (overlay_) {
                draw_overlay(window, pacer);
            }
            window.present_indexed({.pixels = &canvas_, .base = &palette()}, where_);
            ++frame;
            if (max_frames != 0 && frame >= max_frames) {
                break;
            }
            pacer.wait();
        }
        window.set_system_cursor_visible(true);
        return frame;
    }

private:
    [[nodiscard]] render::CameraBounds bounds() const { return render::camera_limits(layout_.map_view, zoom_); }

    [[nodiscard]] render::SatelliteGeometry satellite_geometry() const noexcept {
        return render::satellite_geometry(frame_.satellite_stage, layout_.satellite_panel);
    }

    void set_extras(bool on) {
        scroller_.set_options(on ? ui::ScrollOptions::extras() : ui::ScrollOptions::classic());
        dirty_ = true;
    }

    // `1e19:0104` with code 0x35 after a view option changed: clamp and redraw; `marker` also moves the marker.
    void view_changed(bool marker) {
        camera_ = render::clamp_camera(camera_, bounds());
        if (marker) {
            marker_camera_ = camera_;
        }
        dirty_ = true;
    }

    // Events of the right panel (ui.md 4.4) and the digit keys.
    void panel_event(std::uint16_t code) {
        if (code >= 0x31 && code <= 0x39) {
            dirty_ |= scroller_.scroll_code(camera_, code, bounds());
            marker_camera_ = camera_;  // the pad path redraws the marker
            dirty_ = true;
            return;
        }
        if (scroller_.movement_index_code(code)) {
            dirty_ = true;
            return;
        }
        int stage = frame_.satellite_stage;
        if (code == 0x93) {
            stage = std::max(1, stage - 1);
            last_arrow_stage_ = stage;
        } else if (code == 0x95) {
            stage = std::min(3, stage + 1);
            last_arrow_stage_ = stage;
        } else if (code == 0x94) {
            stage = stage == 1 ? (last_arrow_stage_ == 1 ? 3 : last_arrow_stage_) : 1;
        }
        if (stage != frame_.satellite_stage) {
            OA4_LOG_DEBUG("viewer", "satellite stage {} -> {}", frame_.satellite_stage, stage);
            frame_.satellite_stage = stage;  // ensure_canvas() recomputes the layout and clamps
        }
    }

    // (Re)creates the canvas, desktop and layout when the presentation's canvas size or the satellite stage changed.
    void ensure_canvas() {
        if (desk_ && canvas_.size() == where_.logical && layout_stage_ == frame_.satellite_stage) {
            return;
        }
        const Point cursor = desk_ ? desk_->input().position() : Point{420, 300};
        if (canvas_.size() != where_.logical || !desk_) {
            OA4_LOG_INFO("viewer", "map screen canvas {}x{} (scale {}, {})", where_.logical.w, where_.logical.h,
                         where_.scale, classic_ ? "Classic" : "native");
            canvas_.resize(where_.logical);
            // emplace destroys the old desktop first; a separate reset() made GCC release builds report a false
            // -Wmaybe-uninitialized for the destroyed Desktop's members.
            desk_.emplace(canvas_, ui_data_.resources(), cursor_image_);
            // The original's mouse range is x 1..638, y 1..462 (ui.md 4.1); wider canvases keep the same margins.
            desk_->input().set_range(ui::mouse_range(canvas_.size()));
            desk_->input().set_position(cursor);
        }
        layout_ = ui::compute_map_screen_layout(canvas_.size(), frame_.satellite_stage);
        layout_stage_ = frame_.satellite_stage;
        hover_.reset();
        view_changed(true);
    }

    void redraw() {
        dirty_ = false;
        if (scroller_.options().any_extra()) {
            marker_camera_ = camera_;  // extras: the marker always follows
        }
        const render::Rect view = layout_.map_view;
        const render::Camera drawn = rotated_ ? render::rotated_camera(camera_, view, zoom_, bounds()) : camera_;
        const render::MapViewport viewport = render::make_viewport(drawn, view, cut_, zoom_, rotated_);
        const render::SatelliteGeometry g = satellite_geometry();
        ui::draw_map_screen(
            *desk_, layout_, frame_, clock_names_,
            [&](ui::Canvas& c) {
                // Pixels no cell covers (beyond the map edges) stay black instead of keeping the last frame.
                c.framebuffer().fill_rect(layout_.map_view, 0);
                renderer_.draw(c.framebuffer(), map_, viewport, view_state_);
            },
            [&](ui::Canvas& c) {
                render::Framebuffer8& fb = c.framebuffer();
                sat_scroll_ = satellite_.draw_bar(fb, g, sat_scroll_);
                satellite_.draw_rows(fb, map_, g, sat_scroll_);
                render::SatelliteMap::xor_rect(
                    fb, g,
                    render::satellite_marker(g, sat_scroll_, {marker_camera_.cell_x, marker_camera_.cell_y}, view,
                                             zoom_));
                if (hover_) {
                    render::SatelliteMap::xor_rect(fb, g, render::satellite_hover(g, *hover_, view, zoom_));
                }
            });
        if (!renderer_.overflow().empty()) {
            // Half size: the original's terrain also writes the row below the view, over the bottom bar.
            const ui::CursorPause pause(*desk_);
            for (const render::MapRenderer::Pixel& p : renderer_.overflow()) {
                canvas_.put(p.at, p.index);
            }
        }
        if (!desk_->cursor().visible()) {
            desk_->show_cursor();
        }
    }

    // The canvas as it is presented (frame, map, cursor), for local comparisons; the file is game data.
    void write_shot(const render::Rgba32Image& rgba) {
        formats::write_png_rgba(shot_, static_cast<std::uint32_t>(rgba.size.w), static_cast<std::uint32_t>(rgba.size.h),
                                rgba.bytes);
        OA4_LOG_INFO("viewer", "map screen {}x{} written to {} (camera {}, {}, {})", rgba.size.w, rgba.size.h,
                     shot_.string(), camera_.cell_x, camera_.cell_y, palette_label_);
        shot_.clear();
    }

    [[nodiscard]] render::Size view_cells() const noexcept {
        return render::visible_cells({layout_.map_view.w, layout_.map_view.h});
    }

    // Palette of the current date/hour; falls back to PLT1.COL bank 3 when a file is missing.
    const formats::Palette& palette() {
        const render::MapPaletteChoice choice =
            render::map_palette_for(frame_.time.month, frame_.time.hour, day_night_);
        if (const formats::Palette* p = palette_bank(std::string{choice.file}, choice.bank)) {
            palette_label_ = std::string{choice.file} + " bank " + std::to_string(choice.bank);
            return *p;
        }
        if (const formats::Palette* p = palette_bank("PLT1.COL", render::kDaylightBank)) {
            if (palette_label_.find("fallback") == std::string::npos) {
                OA4_LOG_WARN("viewer", "palette {} bank {} is missing; using PLT1.COL bank 3", choice.file,
                             choice.bank);
            }
            palette_label_ = "PLT1.COL bank 3 (fallback)";
            return *p;
        }
        throw std::runtime_error("PLT1.COL is missing from the game folder " + game_dir_.string());
    }

    const formats::Palette* palette_bank(const std::string& file, int bank) const {
        const auto idx = ui_data_.cache.find_palette(file + " #" + std::to_string(bank));
        return idx ? &ui_data_.cache.palettes()[*idx].palette : nullptr;
    }

    Point to_canvas(float x, float y) const {
        const Point p = render::window_to_logical(
            where_, {static_cast<std::int32_t>(std::floor(x)), static_cast<std::int32_t>(std::floor(y))});
        return render::clamp_to_logical(where_, p);
    }

    void handle(const platform::Event& event, platform::Window& window) {
        using namespace platform;
        if (std::holds_alternative<QuitEvent>(event)) {
            running_ = false;
        } else if (const auto* key = std::get_if<KeyEvent>(&event)) {
            handle_key(*key, window);
        } else if (const auto* motion = std::get_if<MouseMotionEvent>(&event)) {
            mouse_inside_ = true;
            const Point p = to_canvas(motion->x, motion->y);
            desk_->input().mouse_move(p);
            update_hover(desk_->input().position());
            if (scroller_.dragging()) {
                dirty_ |= scroller_.drag_move(camera_, p, bounds());
            }
        } else if (const auto* button = std::get_if<MouseButtonEvent>(&event)) {
            handle_button(*button, window);
        } else if (const auto* wheel = std::get_if<MouseWheelEvent>(&event)) {
            if (!window.ui_wants_mouse()) {
                dirty_ |= scroller_.wheel(camera_, wheel->dx, wheel->dy, shift_left_ || shift_right_, bounds());
            }
        } else if (const auto* win = std::get_if<WindowEvent>(&event)) {
            if (win->kind == WindowEvent::Kind::mouse_left || win->kind == WindowEvent::Kind::focus_lost) {
                mouse_inside_ = false;
                scroller_.release_keys();
            } else if (win->kind == WindowEvent::Kind::mouse_entered) {
                mouse_inside_ = true;
            }
        }
    }

    // While the cursor is over the satellite map an XOR rectangle of the view's size follows it.
    void update_hover(Point cursor) {
        const bool inside = render::satellite_in_box(satellite_geometry(), cursor);
        if (inside && hover_ != cursor) {
            hover_ = cursor;
            dirty_ = true;
        } else if (!inside && hover_) {
            hover_.reset();
            dirty_ = true;
        }
    }

    void set_zoom(int zoom) {
        zoom_ = zoom;
        view_changed(true);
    }
    void set_cut(int cut) {
        cut_ = std::clamp(cut, 0, 15);
        view_changed(false);
    }

    void handle_key(const platform::KeyEvent& key, platform::Window& window) {
        if (key.scancode == kScancodeLeftShift) {
            shift_left_ = key.down;
            return;
        }
        if (key.scancode == kScancodeRightShift) {
            shift_right_ = key.down;
            if (!key.down) {
                scroller_.release_keys();
            }
            return;
        }
        const ui::KeyInput input = translate_key(key, shift_left_, shift_right_);
        if (const auto dir = arrow_direction(input.key); dir && !key.repeat) {
            scroller_.set_key_held(*dir, key.down && shift_right_);
        }
        if (!key.down) {
            return;
        }
        switch (key.keycode) {
            case platform::keys::escape:
                running_ = false;
                return;
            case platform::keys::f11:
                window.set_fullscreen(!window.fullscreen());
                return;
            case kF1:
                overlay_ = !overlay_;
                return;
            case kF2:
                classic_ = !classic_;
                return;
            case kF3:
                set_extras(!scroller_.options().any_extra());
                return;
            case kF5:
                set_zoom(zoom_ == 1 ? 2 : 1);
                return;
            case kF6:
                rotated_ = !rotated_;
                dirty_ = true;
                return;
            case kF7:
                view_state_.mesh = view_state_.mesh == 0 ? 4 : 0;
                dirty_ = true;
                return;
            case kF8:
                set_cut(cut_ - 1);
                return;
            case kF9:
                set_cut(cut_ + 1);
                return;
            default:
                break;
        }
        if (!window.ui_wants_keyboard()) {
            desk_->input().key(input);
        }
    }

    // Left press on the right panel: satellite map and bar, stage arrows, pad and movement index.
    void panel_click(Point p) {
        const render::SatelliteGeometry g = satellite_geometry();
        if (render::satellite_in_box(g, p)) {
            const Point cell = render::satellite_click_camera(g, sat_scroll_, p, layout_.map_view, zoom_);
            camera_ = render::clamp_camera({.cell_x = cell.x, .cell_y = cell.y}, bounds());
            marker_camera_ = camera_;
            dirty_ = true;
            return;
        }
        if (render::satellite_in_bar(g, p)) {
            sat_scroll_ = render::satellite_scroll_at(g, tables_.satellite, p.x);
            dirty_ = true;
            return;
        }
        for (const PanelBox& b : kPanelBoxes) {
            const std::int32_t ox = b.right_column ? canvas_.width() - kRightColumn : layout_.satellite_x;
            if (p.x >= ox + b.x0 && p.x <= ox + b.x1 && p.y >= b.y0 && p.y <= b.y1) {
                panel_event(b.code);
                return;
            }
        }
    }

    void handle_button(const platform::MouseButtonEvent& button, const platform::Window& window) {
        const Point p = to_canvas(button.x, button.y);
        if (button.button == platform::MouseButton::middle) {
            if (button.down && !window.ui_wants_mouse()) {
                scroller_.drag_begin(p);
            } else if (!button.down) {
                scroller_.drag_end();
            }
            return;
        }
        if (window.ui_wants_mouse() && button.down) {
            return;
        }
        if (button.button == platform::MouseButton::left || button.button == platform::MouseButton::right) {
            desk_->input().mouse_move(p);
            desk_->input().mouse_button(
                button.button == platform::MouseButton::left ? ui::Button::left : ui::Button::right, button.down);
        }
        if (button.button == platform::MouseButton::left && button.down && p.x >= layout_.satellite_x) {
            panel_click(desk_->input().position());
        }
    }

    void draw_overlay(const platform::Window& window, const platform::FramePacer& pacer) {
        ImGui::SetNextWindowPos(ImVec2(8, 8), ImGuiCond_FirstUseEver);
        ImGui::Begin("Map screen (F1)", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
        ImGui::Text("%s", name_.c_str());
        ImGui::Text("%.1f fps, %.2f ms/frame", pacer.fps(), pacer.frame_ms());
        const render::Size px = window.pixel_size();
        ImGui::Text("window %d x %d px, canvas %d x %d, scale %d", px.w, px.h, canvas_.width(), canvas_.height(),
                    where_.scale);
        ImGui::Text("map view %d,%d %d x %d (%d x %d cells)", layout_.map_view.x, layout_.map_view.y,
                    layout_.map_view.w, layout_.map_view.h, view_cells().w, view_cells().h);
        const render::CameraBounds b = bounds();
        ImGui::Text("camera cell %d, %d + %d, %d px (range %d..%d, %d..%d)", camera_.cell_x, camera_.cell_y,
                    camera_.offset.x, camera_.offset.y, b.min.x, b.max.x, b.min.y, b.max.y);
        ImGui::Text("satellite marker at %d, %d, scroll offset %d", marker_camera_.cell_x, marker_camera_.cell_y,
                    sat_scroll_);
        const Point cursor = desk_->input().position();
        ImGui::Text("cursor %d, %d", cursor.x, cursor.y);
        ImGui::Separator();
        bool classic = classic_;
        if (ImGui::Checkbox("Classic 640x480 (F2)", &classic)) {
            classic_ = classic;
        }
        if (!classic_) {
            ImGui::SliderInt("UI zoom (0 = auto)", &settings_.zoom, 0, 8);
        }
        int stage = frame_.satellite_stage;
        if (ImGui::SliderInt("satellite stage", &stage, 1, 3)) {
            frame_.satellite_stage = stage;
        }
        ImGui::Separator();
        ImGui::TextUnformatted("view (the original's options)");
        bool half = zoom_ == 2;
        if (ImGui::Checkbox("half size / WIDE (F5)", &half)) {
            set_zoom(half ? 2 : 1);
        }
        int cut = cut_;
        if (ImGui::SliderInt("deepest level D (F8/F9)", &cut, 0, 15)) {
            set_cut(cut);
        }
        dirty_ |= ImGui::Checkbox("180 degree view (F6)", &rotated_);
        bool mesh = view_state_.mesh != 0;
        if (ImGui::Checkbox("mesh (F7)", &mesh)) {
            view_state_.mesh = mesh ? 4 : 0;
            dirty_ = true;
        }
        ui::ScrollOptions o = scroller_.options();
        bool changed = ImGui::SliderInt("movement index", &o.step, 1, render::kMaxScrollStep);
        ImGui::Separator();
        ImGui::TextUnformatted("palette");
        dirty_ |= ImGui::SliderInt("month", &frame_.time.month, 1, 12);
        dirty_ |= ImGui::SliderInt("hour", &frame_.time.hour, 0, 23);
        dirty_ |= ImGui::Checkbox("day/night colours", &day_night_);
        dirty_ |= ImGui::Checkbox("12-hour clock", &frame_.hour12);
        ImGui::Text("%s (season %d)", palette_label_.c_str(), render::season_of_month(frame_.time.month));
        ImGui::Separator();
        ImGui::TextUnformatted("remake extras (F3 toggles all)");
        changed |= ImGui::Checkbox("smooth scrolling", &o.smooth);
        changed |= ImGui::Checkbox("drag (middle button)", &o.drag);
        changed |= ImGui::Checkbox("edge scrolling", &o.edge);
        changed |= ImGui::Checkbox("wheel", &o.wheel);
        if (changed) {
            scroller_.set_options(o);
            dirty_ = true;
        }
        ImGui::TextUnformatted("Right Shift + arrows or 1-9: scroll; arrows: cursor; Esc: quit");
        ImGui::End();
    }

    std::filesystem::path game_dir_;
    world::MapData map_;
    render::MapGraphics graphics_;
    world::GameTables tables_;
    render::MapRenderer renderer_;
    render::SatelliteMap satellite_;
    DataSet data_;
    GameUiData ui_data_;
    ui::CursorImage cursor_image_{};
    ui::ClockNames clock_names_{};
    std::string name_;

    render::Framebuffer8 canvas_;
    std::optional<ui::Desktop> desk_;
    ui::MapScreenLayout layout_{};
    int layout_stage_ = 0;
    ui::MapFrameState frame_{};
    render::MapViewState view_state_{};
    render::Camera camera_{};
    render::Camera marker_camera_{};  // where the satellite marker was last drawn (not moved by Right Shift scrolling)
    ui::MapScroller scroller_;
    int zoom_ = 1;
    int cut_ = 15;
    bool rotated_ = false;
    int sat_scroll_ = 0;        // DS:0x0EB4: first satellite column
    int last_arrow_stage_ = 3;  // DS:0x0EB0: last stage set with the arrows
    std::optional<Point> hover_;
    std::string palette_label_;
    std::filesystem::path shot_;

    render::ScalingSettings settings_{};
    render::Presentation where_{};
    bool classic_ = false;
    bool day_night_ = true;  // DS:0x0EEC is 1 when there is no settings file (palettes.md)
    bool overlay_ = true;
    bool dirty_ = true;
    bool running_ = true;
    bool mouse_inside_ = false;
    bool shift_left_ = false;
    bool shift_right_ = false;
};

}  // namespace

std::uint64_t run_map_viewer(platform::Window& window, const MapViewerOptions& options, std::uint64_t max_frames,
                             std::int32_t fps) {
    OA4_LOG_SCOPE("run_map_viewer", "map={} exe={} game={}", options.map.string(), options.exe.string(),
                  options.game.string());
    MapScreen screen(options);
    return screen.run(window, max_frames, fps);
}

}  // namespace oa4::viewer
