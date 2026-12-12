#include "ui_demo.hpp"

#include <format>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

#include "assets.hpp"
#include "data_set.hpp"
#include "game_ui.hpp"
#include "oa4/core/log.hpp"
#include "oa4/formats/byte_source.hpp"
#include "oa4/formats/png.hpp"
#include "oa4/platform/events.hpp"
#include "oa4/platform/frame_pacer.hpp"
#include "oa4/render/framebuffer.hpp"
#include "oa4/render/scaling.hpp"
#include "oa4/ui/clock.hpp"
#include "oa4/ui/desktop.hpp"
#include "oa4/ui/map_frame.hpp"
#include "oa4/ui/message.hpp"
#include "oa4/ui/title_flow.hpp"

namespace oa4::viewer {
namespace {

// The game's own executable holds the cursor image and the weekday/month names (read at run time, never embedded).
struct ExeData {
    ui::CursorImage cursor;
    ui::ClockNames names;
};

ExeData read_exe_data(const DataSet& d) {
    const AssetFile* exe_file = d.find("_.EXE.orig");
    if (exe_file == nullptr) {
        exe_file = &need_file(d, "_.EXE");
    }
    const formats::FileSource exe(exe_file->path);
    const auto bytes = exe.read_vector(0, static_cast<std::size_t>(exe.size()));
    return {ui::read_cursor_from_exe(bytes), ui::read_clock_names_from_exe(bytes)};
}

// Everything the UI needs, loaded once.
struct DemoData {
    explicit DemoData(const DataSet& d)
        : data(d),
          game(d),
          dial(load_messages(need_file(d, "DIALH.TXT"))),
          pname(load_messages(need_file(d, "PNAME.TXT"))),
          exe(read_exe_data(d)) {}
    [[nodiscard]] ui::UiResources resources() { return game.resources(&dial, &pname); }
    [[nodiscard]] const formats::Palette& palette(const char* label) const {
        const auto idx = game.cache.find_palette(label);
        if (!idx) {
            throw std::runtime_error(std::format("ui demo: palette {} is missing", label));
        }
        return game.cache.palettes()[*idx].palette;
    }

    const DataSet& data;
    GameUiData game;
    formats::MessageTable dial;
    formats::MessageTable pname;
    ExeData exe;
};

// Secretary's question after "Neues Spiel" (speaker 135 = own text, variant 1; ui.md section 3).
ui::ResolvedMessage secretary_message(const DemoData& d) {
    const auto m = ui::resolve_message({.speaker = 1135,
                                        .dialog = 0,
                                        .own_text = "ENTSCHULDIGEN SIE DIESE EINSCHALTUNG, HABEN SIE DIE HEUTIGE "
                                                    "PRESSE GELESEN ?"},
                                       d.dial, d.pname, true, {});
    return *m;
}

// Index of the PNAME record whose text starts with `prefix` (game encoding), -1 when absent.
int find_speaker(const DemoData& d, std::string_view prefix) {
    const auto& recs = d.pname.records();
    for (std::size_t i = 0; i < recs.size(); ++i) {
        if (recs[i].text.starts_with(prefix)) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void click(ui::Desktop& desk, render::Point at, ui::Button b = ui::Button::left) {
    desk.input().mouse_move(at);
    desk.input().mouse_button(b, true);
    desk.input().mouse_button(b, false);
}

void write_scene(const render::Framebuffer8& fb, const formats::Palette& palette, const std::filesystem::path& file) {
    render::Rgba32Image rgba;
    render::to_rgba32(fb, palette, rgba);
    formats::write_png_rgba(file, static_cast<std::uint32_t>(rgba.size.w), static_cast<std::uint32_t>(rgba.size.h),
                            rgba.bytes);
}

}  // namespace

std::size_t dump_ui_scenes(const std::filesystem::path& data_root, const std::filesystem::path& out_dir) {
    OA4_LOG_SCOPE("dump_ui_scenes", "data={} out={}", data_root.string(), out_dir.string());
    std::filesystem::create_directories(out_dir);
    const DataSet set = DataSet::scan(data_root);
    DemoData d(set);
    const formats::Palette& plti = d.palette("PLTI.COL #3");
    const formats::Palette& plt1 = d.palette("PLT1.COL #3");
    std::size_t written = 0;

    {  // title with System menu (capture 0014), then the Neues Spiel window (capture 0016)
        render::Framebuffer8 fb({640, 480});
        ui::Desktop desk(fb, d.resources(), d.exe.cursor);
        ui::TitleFlow flow;
        flow.start(desk);
        write_scene(fb, plti, out_dir / "title-menu.png");
        ++written;
        click(desk, {322, 24});
        flow.update(desk);
        desk.input().mouse_move({322, 24});
        static_cast<void>(desk.poll({}));
        write_scene(fb, plti, out_dir / "new-game.png");
        ++written;
    }
    {  // remake extra (ui.md 5.4): a list of twelve entries with the scroll column, one entry scrolled down
        render::Framebuffer8 fb({640, 480});
        ui::Desktop desk(fb, d.resources(), d.exe.cursor);
        ui::TitleFlow flow;
        flow.list_rows = [](std::uint16_t) {
            std::vector<std::string> rows;
            for (int i = 1; i <= 12; ++i) {
                rows.push_back(std::format(" PLAN {}", i));
            }
            return rows;
        };
        flow.start(desk);
        click(desk, {322, 24});
        flow.update(desk);
        static_cast<void>(flow.scroll_list(desk, 1));
        desk.input().mouse_move({600, 400});
        static_cast<void>(desk.poll({}));
        write_scene(fb, plti, out_dir / "new-game-scroll.png");
        ++written;
    }
    {  // secretary over the title screen (capture 0017): no menu, no cursor
        render::Framebuffer8 fb({640, 480});
        ui::Desktop desk(fb, d.resources(), d.exe.cursor);
        desk.draw_picture("OVER05.256", 0, 0);
        desk.window_defaults.satellite_stage = 1;  // this capture has no top-right corner pixel (stale-stack flag)
        ui::MessageBox box;
        box.open(desk, secretary_message(d));
        desk.hide_cursor();
        write_scene(fb, plti, out_dir / "message-title.png");
        ++written;
    }
    {  // map screen frame with a broker message and the clock (capture 0021)
        render::Framebuffer8 fb({640, 480});
        ui::Desktop desk(fb, d.resources(), d.exe.cursor);
        ui::MapFrameState state;
        state.time = {.weekday = 1, .day = 1, .month = 4, .year = 1, .hour = 10};
        state.hour12 = true;
        ui::draw_map_frame(desk, state, d.exe.names);
        const int speaker = find_speaker(d, "WERTPAPIER");
        if (speaker >= 0) {
            for (const int variant : {0, 1}) {
                ui::MessageBox box;
                const auto m = ui::resolve_message({.speaker = 1000 + 100 * variant + speaker,
                                                    .dialog = 0,
                                                    .own_text = "ACHTUNG, DER FINANZMARKT TRITT IN EINE "
                                                                "REZESSIONSPHASE EIN"},
                                                   d.dial, d.pname, true, {});
                box.open(desk, *m);
                desk.hide_cursor();
                write_scene(fb, plt1, out_dir / std::format("map-message-v{}.png", variant));
                ++written;
                box.close(desk);
            }
        } else {
            OA4_LOG_WARN("viewer", "no PNAME record starts with WERTPAPIER, map message scene skipped");
        }
    }
    OA4_LOG_INFO("viewer", "ui scenes: {} files written to {}", written, out_dir.string());
    return written;
}

std::uint64_t run_ui_demo(platform::Window& window, const std::filesystem::path& data_root, std::uint64_t max_frames,
                          std::int32_t fps) {
    OA4_LOG_SCOPE("run_ui_demo", "data={} frames={} fps={}", data_root.string(), max_frames, fps);
    const DataSet set = DataSet::scan(data_root);
    DemoData d(set);
    window.set_title("OpenA4 UI demo (Classic 640x480)");
    render::Framebuffer8 canvas({640, 480});
    ui::Desktop desk(canvas, d.resources(), d.exe.cursor);
    const formats::Palette palette = d.palette("PLTI.COL #3");

    ui::TitleFlow flow;
    flow.on_item = [&](ui::TitleFlow& f, ui::Desktop& dk, std::uint16_t code) {
        OA4_LOG_INFO("viewer", "menu event {:#x}", code);
        if (code == ui::system_menu::options || code == ui::system_menu::speed || code == 'm') {
            f.show_message(dk, secretary_message(d));  // stand-in for the windows of later milestones
        }
    };
    flow.start(desk);
    flow.show_message(desk, secretary_message(d));

    render::ScalingSettings scaling;
    scaling.mode = render::AspectMode::fixed;
    render::Presentation where = render::compute_presentation(window.pixel_size(), scaling);
    where.curvature = window.effect_status().curvature;  // #442
    render::Rgba32Image rgba;
    platform::FramePacer pacer(fps);
    bool shift_left = false;
    bool shift_right = false;
    bool running = true;
    std::uint64_t frame = 0;
    while (running && !flow.quit_requested()) {
        where = render::compute_presentation(window.pixel_size(), scaling);
        where.curvature = window.effect_status().curvature;
        while (auto event = window.poll_event()) {
            if (std::holds_alternative<platform::QuitEvent>(*event)) {
                running = false;
            } else if (const auto* key = std::get_if<platform::KeyEvent>(&*event)) {
                if (key->scancode == kScancodeLeftShift) {
                    shift_left = key->down;
                } else if (key->scancode == kScancodeRightShift) {
                    shift_right = key->down;
                } else if (key->down && key->keycode == platform::keys::f11) {
                    window.set_fullscreen(!window.fullscreen());
                } else if (key->down) {
                    desk.input().key(translate_key(*key, shift_left, shift_right));
                }
            } else if (const auto* motion = std::get_if<platform::MouseMotionEvent>(&*event)) {
                const auto p = render::window_to_logical(
                    where, {static_cast<std::int32_t>(motion->x), static_cast<std::int32_t>(motion->y)});
                desk.input().mouse_move(render::clamp_to_logical(where, p));
            } else if (const auto* btn = std::get_if<platform::MouseButtonEvent>(&*event)) {
                if (btn->button == platform::MouseButton::left || btn->button == platform::MouseButton::right) {
                    const auto p = render::window_to_logical(
                        where, {static_cast<std::int32_t>(btn->x), static_cast<std::int32_t>(btn->y)});
                    desk.input().mouse_move(render::clamp_to_logical(where, p));
                    desk.input().mouse_button(
                        btn->button == platform::MouseButton::left ? ui::Button::left : ui::Button::right, btn->down);
                }
            }
        }
        flow.update(desk);
        window.begin_ui_frame();
        render::to_rgba32(canvas, palette, rgba);
        window.present(rgba, where);
        ++frame;
        if (max_frames != 0 && frame >= max_frames) {
            break;
        }
        pacer.wait();
    }
    return frame;
}

}  // namespace oa4::viewer
