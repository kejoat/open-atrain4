#pragma once
// The asset browser (M2.8): file list and controls as ImGui panels on the left, the preview in the 640x480 indexed
// canvas on the right at an integer scale (ADR 0007), ImGui labels on top.
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "assets.hpp"
#include "data_set.hpp"
#include "oa4/formats/font.hpp"
#include "oa4/formats/sprites.hpp"
#include "oa4/formats/texts.hpp"
#include "oa4/formats/voc.hpp"
#include "oa4/platform/audio.hpp"
#include "oa4/platform/events.hpp"
#include "oa4/platform/window.hpp"
#include "oa4/render/framebuffer.hpp"
#include "oa4/render/scaling.hpp"

namespace oa4::viewer {

class Browser {
public:
    static constexpr render::Size kCanvasSize{640, 480};

    // `audio` may be null (no sound device). `data` must outlive the browser.
    Browser(const DataSet& data, platform::AudioOutput* audio, ModAssets* mods = nullptr);

    // Runs until the window is closed or `max_frames` frames were presented (0 = no limit). Returns the number of
    // frames presented.
    // `gpu_shot` (with max_frames): hidden-window screenshot of the last frame as the GPU drew it (display effects).
    std::uint64_t run(platform::Window& window, std::uint64_t max_frames, std::int32_t fps,
                      const std::filesystem::path& gpu_shot = {});

    // Renders every picture, sprite sheet, font and layout window like the browser would and writes PNGs into `dir`
    // (no window needed). Returns the number of files written; failures are logged and counted in `failed`.
    std::size_t export_all(const std::filesystem::path& dir, std::size_t& failed);

private:
    enum class View : std::uint8_t { none, image, sprites, font, layout, messages, sound };

    // One of the 512 sprites (full size; the half-size picture is computed when drawn).
    struct SpriteCell {
        bool ok = false;
        formats::Sprite full;
    };

    void select(const AssetFile* file);
    void load_selected();
    void load_sprites();

    void handle_event(const platform::Event& event, platform::Window& window);
    void click_canvas(render::Point p);
    [[nodiscard]] render::Presentation layout(const platform::Window& window);

    // Canvas drawing.
    void draw_canvas(render::Framebuffer8& canvas);
    void draw_sprites(render::Framebuffer8& canvas);
    void draw_font(render::Framebuffer8& canvas);
    void draw_layout(render::Framebuffer8& canvas);

    // ImGui.
    void draw_ui(const platform::Window& window);
    void draw_file_list();
    void draw_details();
    void draw_palette_combo();
    void draw_sprite_controls();
    void draw_font_controls();
    void draw_layout_controls();
    void draw_sound_controls();
    void draw_messages();
    void draw_export();
    void label_canvas_text(render::Point at, const std::string& text, std::uint32_t color) const;
    bool export_current(const std::string& suffix = {});
    [[nodiscard]] const formats::Palette& current_palette() const;
    void play_sound();
    void stop_sound();

    const DataSet& data_;
    AssetCache cache_;
    platform::AudioOutput* audio_;

    // Selection.
    const AssetFile* selected_ = nullptr;
    View view_ = View::none;
    std::string error_;  // load error of the selected asset, shown in the UI
    std::string info_;
    std::array<char, 64> filter_{};

    // Palette: index into cache_.palettes(), -1 = the image's own palette.
    int palette_index_ = 0;
    std::optional<formats::Palette> own_palette_;

    // Image view.
    formats::IndexedImage image_;

    // Sprite view.
    std::vector<SpriteCell> sprites_;
    std::size_t sprite_failures_ = 0;
    int sprite_first_row_ = 0;
    int sprite_selected_ = 0;
    bool sprite_half_ = false;
    int sprite_parity_ = 0;
    bool sprite_transparent_ = true;
    int sprite_bg_ = 11;

    // Font view.
    std::unique_ptr<formats::BitmapFont> font_;
    std::array<char, 128> test_text_{};
    int font_fg_ = 0;
    int font_bg_ = 11;

    // Layout and message views.
    std::optional<formats::A4Fmt> fmt_;
    int fmt_window_ = 0;
    std::vector<std::string> fmt_skipped_;  // "3 x P (picture)" for record kinds the preview cannot draw
    std::optional<formats::MessageTable> messages_;

    // Sound view.
    std::optional<formats::PcmSound> sound_;

    // Export.
    std::array<char, 512> export_dir_{};
    std::string export_status_;
    const render::Framebuffer8* canvas_ = nullptr;  // the canvas of the current frame (for export)

    // Layout of the current frame.
    render::Presentation where_;
    float density_ = 1.0F;   // window pixels per ImGui point
    float panel_pts_ = 360;  // width of the left panel in ImGui points
    bool running_ = true;
};

}  // namespace oa4::viewer
