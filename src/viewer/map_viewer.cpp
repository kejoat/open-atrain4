#include "map_viewer.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <variant>

#include "oa4/core/log.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/formats/palette.hpp"
#include "oa4/platform/events.hpp"
#include "oa4/platform/frame_pacer.hpp"
#include "oa4/render/framebuffer.hpp"
#include "oa4/render/map_view.hpp"
#include "oa4/render/scaling.hpp"
#include "oa4/world/exe_tables.hpp"
#include "oa4/world/map_data.hpp"

namespace oa4::viewer {
namespace {

// SDL keycodes of the arrow keys (stable SDL3 values; platform/events.hpp names only a few keys).
constexpr platform::Keycode kRight = 0x4000004F;
constexpr platform::Keycode kLeft = 0x40000050;
constexpr platform::Keycode kDown = 0x40000051;
constexpr platform::Keycode kUp = 0x40000052;

constexpr std::int32_t kCellWidth = 32;      // one column step moves the picture 32 pixels
constexpr std::int32_t kRowPairHeight = 16;  // two rows (keeps the stagger) move it 16 pixels
constexpr std::int32_t kMaxCell = world::kMapSize - 1;

class MapViewer {
public:
    explicit MapViewer(const MapViewerOptions& options)
        : map_(world::MapData::load(options.map)),
          graphics_(render::MapGraphics::load(game_dir(options))),
          renderer_(graphics_, world::read_exe_tables(formats::FileSource(options.exe))),
          palette_(formats::read_col(formats::FileSource(game_dir(options) / "PLT1.COL")).bank(3)) {
        view_.cell_x = std::clamp(options.cell_x, 0, kMaxCell);
        view_.cell_y = std::clamp(options.cell_y, 0, kMaxCell - 1);
        settings_.mode = render::AspectMode::fixed;
        const world::MapInfo info = map_.info();
        OA4_LOG_INFO("viewer", "map '{}' from {}, view at cell ({}, {})", info.name, options.map.string(), view_.cell_x,
                     view_.cell_y);
    }

    std::uint64_t run(platform::Window& window, std::uint64_t max_frames, std::int32_t fps) {
        window.set_title("OpenA4 viewer - map " + map_.info().name);
        platform::FramePacer pacer(fps);
        render::Framebuffer8 canvas(render::kClassicSize);
        render::Rgba32Image rgba;
        std::uint64_t frame = 0;
        bool dirty = true;
        while (running_) {
            where_ = render::compute_presentation(window.pixel_size(), settings_);
            while (auto event = window.poll_event()) {
                dirty |= handle(*event, window);
            }
            if (dirty) {
                canvas.fill(0);
                renderer_.draw(canvas, map_, view_);
                render::to_rgba32(canvas, palette_, rgba);
                dirty = false;
            }
            window.begin_ui_frame();
            ImGui::SetNextWindowPos(ImVec2(8, 8), ImGuiCond_FirstUseEver);
            ImGui::Begin("Map", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
            ImGui::Text("top-left cell %d, %d", view_.cell_x, view_.cell_y);
            ImGui::TextUnformatted("arrows / drag: scroll, Esc: quit");
            ImGui::End();
            window.present(rgba, where_);
            ++frame;
            if (max_frames != 0 && frame >= max_frames) {
                break;
            }
            pacer.wait();
        }
        return frame;
    }

private:
    static std::filesystem::path game_dir(const MapViewerOptions& o) {
        return o.game.empty() ? o.exe.parent_path() : o.game;
    }

    // Moves the view by whole cells; returns true if it changed.
    bool scroll(std::int32_t dx, std::int32_t dy_rows) {
        const std::int32_t x = std::clamp(view_.cell_x + dx, 0, kMaxCell);
        const std::int32_t y = std::clamp(view_.cell_y + dy_rows, 0, kMaxCell - 1);
        if (x == view_.cell_x && y == view_.cell_y) {
            return false;
        }
        view_.cell_x = x;
        view_.cell_y = y;
        OA4_LOG_DEBUG("viewer", "map view at cell ({}, {})", x, y);
        return true;
    }

    bool handle(const platform::Event& event, const platform::Window& window) {
        using namespace platform;
        if (std::holds_alternative<QuitEvent>(event)) {
            running_ = false;
        } else if (const auto* key = std::get_if<KeyEvent>(&event); key != nullptr && key->down) {
            if (window.ui_wants_keyboard()) {
                return false;
            }
            switch (key->keycode) {
                case keys::escape:
                    running_ = false;
                    return false;
                case kLeft:
                    return scroll(-1, 0);
                case kRight:
                    return scroll(1, 0);
                case kUp:
                    return scroll(0, -2);
                case kDown:
                    return scroll(0, 2);
                default:
                    break;
            }
        } else if (const auto* button = std::get_if<MouseButtonEvent>(&event);
                   button != nullptr && button->button == MouseButton::left) {
            dragging_ = button->down && !window.ui_wants_mouse();
            drag_x_ = drag_y_ = 0;
            last_ = render::window_to_logical(where_, {static_cast<std::int32_t>(std::floor(button->x)),
                                                       static_cast<std::int32_t>(std::floor(button->y))});
        } else if (const auto* motion = std::get_if<MouseMotionEvent>(&event); motion != nullptr && dragging_) {
            const render::Point p = render::window_to_logical(
                where_,
                {static_cast<std::int32_t>(std::floor(motion->x)), static_cast<std::int32_t>(std::floor(motion->y))});
            drag_x_ += p.x - last_.x;
            drag_y_ += p.y - last_.y;
            last_ = p;
            // Dragging moves the map with the mouse: right -> smaller cell numbers.
            const std::int32_t cells = drag_x_ / kCellWidth;
            const std::int32_t pairs = drag_y_ / kRowPairHeight;
            drag_x_ -= cells * kCellWidth;
            drag_y_ -= pairs * kRowPairHeight;
            return (cells != 0 || pairs != 0) && scroll(-cells, -2 * pairs);
        }
        return false;
    }

    world::MapData map_;
    render::MapGraphics graphics_;
    render::MapRenderer renderer_;
    formats::Palette palette_;
    render::MapViewport view_{};
    render::ScalingSettings settings_{};
    render::Presentation where_{};
    bool running_ = true;
    bool dragging_ = false;
    std::int32_t drag_x_ = 0;
    std::int32_t drag_y_ = 0;
    render::Point last_{};
};

}  // namespace

std::uint64_t run_map_viewer(platform::Window& window, const MapViewerOptions& options, std::uint64_t max_frames,
                             std::int32_t fps) {
    OA4_LOG_SCOPE("run_map_viewer", "map={} exe={} game={}", options.map.string(), options.exe.string(),
                  options.game.string());
    MapViewer viewer(options);
    return viewer.run(window, max_frames, fps);
}

}  // namespace oa4::viewer
