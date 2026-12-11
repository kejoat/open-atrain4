#include "browser.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <exception>
#include <filesystem>
#include <format>
#include <map>
#include <stdexcept>
#include <string_view>
#include <variant>

#include "draw.hpp"
#include "oa4/core/log.hpp"
#include "oa4/formats/error.hpp"
#include "oa4/formats/png.hpp"
#include "oa4/formats/wav.hpp"
#include "oa4/platform/frame_pacer.hpp"

namespace oa4::viewer {

namespace {

using namespace oa4::formats;

constexpr std::int32_t kCellW = 40;
constexpr std::int32_t kCellH = 48;
constexpr std::int32_t kGridCols = 16;
constexpr std::int32_t kGridRows = 10;
constexpr std::int32_t kSpriteRows = static_cast<std::int32_t>(kSpriteCount) / kGridCols;  // 32
constexpr float kPanelWidth = 360.0F;                                                      // ImGui points at scale 1
constexpr std::uint8_t kTextBackdrop = 0xFF;  // "transparent" colour while drawing text over boxes
constexpr std::string_view kDefaultTestText = "HELLO WORLD 0123456789";
constexpr ImU32 kWhite = IM_COL32(255, 255, 255, 255);
constexpr ImU32 kGrey = IM_COL32(150, 150, 150, 255);
const ImVec4 kErrorColor(1.0F, 0.45F, 0.4F, 1.0F);

// Colour of an `L` record: the original maps small numbers through a table (texts.md), other values are indices.
std::uint8_t map_corner_color(std::int32_t n) {
    switch (n) {
        case 0:
        case 10:
            return 0x0B;
        case 1:
            return 0xC1;
        case 4:
        case 7:
            return 0x90;
        case 5:
            return 0xBB;
        case 8:
        case 13:
            return 0x0F;
        case 11:
            return 0xCB;
        case 12:
            return 0xCC;
        case 14:
            return 0xB7;
        case 15:
            return 0xBF;
        default:
            break;
    }
    return static_cast<std::uint8_t>(n);
}

IndexedImage glyph_image(const BitmapFont& font, std::size_t index, std::uint8_t fg, std::uint8_t bg) {
    IndexedImage img;
    img.width = BitmapFont::kCellWidth;
    img.height = font.cell_height();
    img.pixels.resize(static_cast<std::size_t>(img.width) * img.height);
    const auto rows = font.glyph(index);
    for (std::uint32_t y = 0; y < img.height; ++y) {
        for (std::uint32_t x = 0; x < img.width; ++x) {
            img.pixels[static_cast<std::size_t>(y) * img.width + x] = ((rows[y] >> (7U - x)) & 1U) != 0 ? fg : bg;
        }
    }
    return img;
}

IndexedImage palette_swatches(std::uint32_t cell) {
    IndexedImage img;
    img.width = 16 * cell;
    img.height = 16 * cell;
    img.pixels.resize(static_cast<std::size_t>(img.width) * img.height);
    for (std::uint32_t y = 0; y < img.height; ++y) {
        for (std::uint32_t x = 0; x < img.width; ++x) {
            img.pixels[static_cast<std::size_t>(y) * img.width + x] =
                static_cast<std::uint8_t>((y / cell) * 16 + x / cell);
        }
    }
    return img;
}

std::uint8_t clamp_index(int v) {
    return static_cast<std::uint8_t>(std::clamp(v, 0, 255));
}

// Glyph grid geometry shared by drawing and labels.
std::int32_t font_cell_height(const BitmapFont& font) {
    return static_cast<std::int32_t>(font.cell_height()) + 22;
}

}  // namespace

Browser::Browser(const DataSet& data, platform::AudioOutput* audio, ModAssets* mods)
    : data_(data), cache_(data, mods), audio_(audio) {
    static_assert(kDefaultTestText.size() < std::tuple_size_v<decltype(test_text_)>);
    std::ranges::copy(kDefaultTestText, test_text_.begin());  // the array is zero-filled: stays terminated
    for (const AssetFile& f : data.files()) {
        if (f.kind != AssetKind::other) {
            select(&f);
            break;
        }
    }
}

// ---------------------------------------------------------------- selection and loading

void Browser::select(const AssetFile* file) {
    stop_sound();
    selected_ = file;
    view_ = View::none;
    error_.clear();
    info_.clear();
    own_palette_.reset();
    sound_.reset();
    fmt_.reset();
    messages_.reset();
    font_.reset();
    image_ = {};
    sprites_.clear();
    export_status_.clear();
    if (file == nullptr) {
        return;
    }
    palette_index_ = static_cast<int>(cache_.default_palette_for(*file));
    load_selected();
}

void Browser::load_selected() {
    const AssetFile& file = *selected_;
    OA4_LOG_SCOPE("Browser::load_selected", "file={}", file.path.string());
    try {
        switch (file.kind) {
            case AssetKind::image_256:
            case AssetKind::image_lbm: {
                LoadedImage loaded = load_image(file);
                cache_.replace_image(file, loaded);
                image_ = std::move(loaded.image);
                own_palette_ = loaded.own_palette;
                info_ = loaded.info;
                if (own_palette_) {
                    palette_index_ = -1;
                }
                view_ = View::image;
                break;
            }
            case AssetKind::palette_col:
            case AssetKind::palette_pal: {
                image_ = palette_swatches(24);
                const auto label = file.kind == AssetKind::palette_col ? file.key + " #0" : file.key;
                if (const auto idx = cache_.find_palette(label)) {
                    palette_index_ = static_cast<int>(*idx);
                }
                info_ = "256 colours; pick another bank in the palette box";
                view_ = View::image;
                break;
            }
            case AssetKind::sprite_sheet:
            case AssetKind::tile_directory:
                load_sprites();
                sprite_first_row_ = file.kind == AssetKind::sprite_sheet ? (file.key[2] - '1') * 4 : 0;
                sprite_selected_ = sprite_first_row_ * kGridCols;
                break;
            case AssetKind::font_m16:
            case AssetKind::font_m08:
                font_ = std::make_unique<BitmapFont>(cache_.font_file(file));
                info_ = std::format("{} glyphs, cell 8 x {}, {} variant", font_->glyph_count(), font_->cell_height(),
                                    font_->variant() == FontVariant::large ? "large" : "small");
                view_ = View::font;
                break;
            case AssetKind::layout_fmt:
                fmt_ = load_fmt(file);
                cache_.replace_texts(file, *fmt_);
                info_ = std::format("{} windows, {} records", fmt_->windows().size(), fmt_->record_count());
                fmt_window_ = 0;
                view_ = View::layout;
                break;
            case AssetKind::messages_dial:
            case AssetKind::messages_pname:
                messages_ = load_messages(file);
                cache_.replace_texts(file, *messages_);
                info_ = std::format("{} records of {} bytes", messages_->records().size(), messages_->record_size());
                view_ = View::messages;
                break;
            case AssetKind::sound_voc:
                sound_ = cache_.sound(file);
                view_ = View::sound;
                break;
            case AssetKind::sound_flac:
                view_ = View::sound;  // decoded on Play (a track is large)
                info_ = "CD track, 44100 Hz stereo (decoded when played)";
                break;
            case AssetKind::other:
                break;
        }
        if (view_ == View::sound && sound_) {
            const auto frames = sound_->samples.size() / sound_->channels;
            info_ = std::format("{} Hz, {} channel(s), {} samples, {:.2f} s", sound_->sample_rate, sound_->channels,
                                frames, static_cast<double>(frames) / sound_->sample_rate);
        }
    } catch (const std::exception& e) {
        error_ = e.what();
        view_ = View::none;
        OA4_LOG_ERROR("viewer", "cannot load {}: {}", file.label(), e.what());
    }
}

void Browser::load_sprites() {
    const TileDirectory* dir = cache_.tile_directory();
    if (dir == nullptr) {
        throw FormatError("TILE.DAT is missing or unreadable; the sprite sheets need it (see the load errors below)");
    }
    sprites_.assign(kSpriteCount, {});
    sprite_failures_ = 0;
    std::size_t loaded = 0;
    for (std::size_t id = 0; id < kSpriteCount; ++id) {
        const SpriteSheet* sheet = cache_.sheet(TileDirectory::sheet_of(id));
        if (sheet == nullptr) {
            continue;  // missing sheet: reported once by the cache
        }
        try {
            sprites_[id].full = sheet->sprite(*dir, id);
            cache_.replace_sprite(id, sprites_[id].full);
            sprites_[id].ok = true;
            ++loaded;
        } catch (const std::exception& e) {
            ++sprite_failures_;
            cache_.add_error(e.what());
        }
    }
    info_ = std::format("{} of {} sprite numbers loaded, {} non-empty in the directory", loaded, kSpriteCount,
                        dir->non_empty_count());
    view_ = View::sprites;
}

const Palette& Browser::current_palette() const {
    if (palette_index_ < 0 && own_palette_) {
        return *own_palette_;
    }
    const auto& list = cache_.palettes();
    const auto idx = static_cast<std::size_t>(std::max(palette_index_, 0));
    return list[std::min(idx, list.size() - 1)].palette;
}

// ---------------------------------------------------------------- audio

void Browser::play_sound() {
    if (audio_ == nullptr) {
        error_ = "there is no audio output on this machine";
        return;
    }
    try {
        if (!sound_) {
            sound_ = cache_.sound(*selected_);
            const auto frames = sound_->samples.size() / sound_->channels;
            info_ = std::format("{} Hz, {} channel(s), {:.1f} s", sound_->sample_rate, sound_->channels,
                                static_cast<double>(frames) / sound_->sample_rate);
        }
        audio_->play(sound_->samples,
                     {.sample_rate = static_cast<std::int32_t>(sound_->sample_rate), .channels = sound_->channels});
        error_.clear();
    } catch (const std::exception& e) {
        error_ = e.what();
        OA4_LOG_ERROR("viewer", "cannot play {}: {}", selected_->label(), e.what());
    }
}

void Browser::stop_sound() {
    if (audio_ != nullptr) {
        audio_->stop();
    }
}

// ---------------------------------------------------------------- main loop and events

render::Presentation Browser::layout(const platform::Window& window) {
    density_ = std::max(window.pixel_density(), 0.1F);
    panel_pts_ = kPanelWidth * std::max(window.display_scale(), 1.0F);
    const render::Size px = window.pixel_size();
    const auto panel_px = std::min(static_cast<std::int32_t>(std::lround(panel_pts_ * density_)), px.w / 2);
    const std::int32_t avail_w = px.w - panel_px;
    const std::int32_t k = std::max(1, std::min(avail_w / kCanvasSize.w, px.h / kCanvasSize.h));
    render::Presentation p;
    p.logical = kCanvasSize;
    p.scale = k;
    p.dest = {panel_px + (avail_w - kCanvasSize.w * k) / 2, (px.h - kCanvasSize.h * k) / 2, kCanvasSize.w * k,
              kCanvasSize.h * k};
    p.curvature = window.effect_status().curvature;  // clicks map through the same warp (#442)
    return p;
}

void Browser::click_canvas(render::Point p) {
    if (view_ != View::sprites || p.x < 0 || p.y < 0) {
        return;
    }
    const std::int32_t col = p.x / kCellW;
    const std::int32_t row = p.y / kCellH;
    if (col >= kGridCols || row >= kGridRows) {
        return;
    }
    const std::int32_t id = (sprite_first_row_ + row) * kGridCols + col;
    if (id < static_cast<std::int32_t>(kSpriteCount)) {
        sprite_selected_ = id;
    }
}

void Browser::handle_event(const platform::Event& event, platform::Window& window) {
    using namespace oa4::platform;
    OA4_LOG_TRACE("viewer", "event: {}", describe(event));
    if (std::holds_alternative<QuitEvent>(event)) {
        running_ = false;
    } else if (const auto* key = std::get_if<KeyEvent>(&event); key != nullptr && key->down && !key->repeat) {
        if (window.ui_wants_keyboard()) {
            return;
        }
        if (key->keycode == keys::escape) {
            running_ = false;
        } else if (key->keycode == keys::f11) {
            window.set_fullscreen(!window.fullscreen());
        }
    } else if (const auto* button = std::get_if<MouseButtonEvent>(&event);
               button != nullptr && button->down && button->button == MouseButton::left) {
        if (!window.ui_wants_mouse()) {
            click_canvas(render::window_to_logical(
                where_, {static_cast<std::int32_t>(button->x), static_cast<std::int32_t>(button->y)}));
        }
    } else if (const auto* wheel = std::get_if<MouseWheelEvent>(&event); wheel != nullptr) {
        if (!window.ui_wants_mouse() && view_ == View::sprites) {
            sprite_first_row_ =
                std::clamp(sprite_first_row_ - static_cast<int>(std::lround(wheel->dy)), 0, kSpriteRows - kGridRows);
        }
    } else if (std::holds_alternative<WindowEvent>(event)) {
        OA4_LOG_DEBUG("viewer", "{}", describe(event));
    }
}

std::uint64_t Browser::run(platform::Window& window, std::uint64_t max_frames, std::int32_t fps,
                           const std::filesystem::path& gpu_shot) {
    OA4_LOG_SCOPE("Browser::run", "max_frames={} fps={}", max_frames, fps);
    window.set_title("OpenA4 viewer - " + data_.root().string());
    platform::FramePacer pacer(fps);
    render::Framebuffer8 canvas(kCanvasSize);
    render::Rgba32Image rgba;
    std::uint64_t frame = 0;
    while (running_) {
        where_ = layout(window);
        while (auto event = window.poll_event()) {
            handle_event(*event, window);
        }
        where_ = layout(window);
        draw_canvas(canvas);
        canvas_ = &canvas;
        window.begin_ui_frame();
        draw_ui(window);
        render::to_rgba32(canvas, current_palette(), rgba);
        if (!gpu_shot.empty() && max_frames != 0 && frame + 1 == max_frames) {
            window.grab_next_frame([&gpu_shot](const render::Rgba32Image& img) {
                formats::write_png_rgba(gpu_shot, static_cast<std::uint32_t>(img.size.w),
                                        static_cast<std::uint32_t>(img.size.h), img.bytes);
            });
        }
        window.present(rgba, where_);
        ++frame;
        if (max_frames != 0 && frame >= max_frames) {
            OA4_LOG_INFO("viewer", "stopping after {} frames (--frames)", frame);
            break;
        }
        pacer.wait();
    }
    canvas_ = nullptr;
    stop_sound();
    return frame;
}

// ---------------------------------------------------------------- canvas

void Browser::draw_canvas(render::Framebuffer8& canvas) {
    canvas.fill(0);
    switch (view_) {
        case View::image:
            blit(canvas, image_, {0, 0});
            break;
        case View::sprites:
            draw_sprites(canvas);
            break;
        case View::font:
            draw_font(canvas);
            break;
        case View::layout:
            draw_layout(canvas);
            break;
        case View::none:
        case View::messages:
        case View::sound:
            break;
    }
}

void Browser::draw_sprites(render::Framebuffer8& canvas) {
    const std::optional<std::uint8_t> transparent = sprite_transparent_ ? std::optional<std::uint8_t>{0} : std::nullopt;
    for (std::int32_t row = 0; row < kGridRows; ++row) {
        for (std::int32_t col = 0; col < kGridCols; ++col) {
            const std::int32_t id = (sprite_first_row_ + row) * kGridCols + col;
            if (id >= static_cast<std::int32_t>(kSpriteCount)) {
                continue;
            }
            const render::Point origin{col * kCellW, row * kCellH};
            canvas.fill_rect({origin.x + 1, origin.y + 1, kCellW - 2, 34}, clamp_index(sprite_bg_));
            const SpriteCell& cell = sprites_[static_cast<std::size_t>(id)];
            if (cell.ok && cell.full.image.height != 0) {
                if (sprite_half_) {
                    const Sprite half = shrink_half(cell.full, static_cast<unsigned>(sprite_parity_));
                    blit(canvas, half.image, {origin.x + (kCellW - 16) / 2, origin.y + 1}, transparent);
                } else {
                    blit(canvas, cell.full.image, {origin.x + 4, origin.y + 1}, transparent);
                }
            }
            if (id == sprite_selected_) {
                outline(canvas, {origin.x, origin.y, kCellW, kCellH}, 255);
            }
        }
    }
}

void Browser::draw_font(render::Framebuffer8& canvas) {
    if (!font_) {
        return;
    }
    const auto fg = clamp_index(font_fg_);
    const auto bg = clamp_index(font_bg_);
    const std::int32_t cell_h = font_cell_height(*font_);
    std::int32_t bottom = 0;
    for (std::size_t g = 0; g < font_->glyph_count(); ++g) {
        const auto col = static_cast<std::int32_t>(g % 16);
        const auto row = static_cast<std::int32_t>(g / 16);
        const render::Point at{col * kCellW + 16, 4 + row * cell_h};
        blit(canvas, glyph_image(*font_, g, fg, bg), at);
        bottom = at.y + static_cast<std::int32_t>(font_->cell_height());
    }
    const std::string game = utf8_to_game_text(test_text_.data());
    blit(canvas, render_text(*font_, game, {.foreground = fg, .background = bg}), {16, bottom + 40});
}

void Browser::draw_layout(render::Framebuffer8& canvas) {
    fmt_skipped_.clear();
    if (!fmt_ || fmt_->windows().empty()) {
        return;
    }
    const auto last = static_cast<int>(fmt_->windows().size()) - 1;
    const FmtWindow& win = fmt_->window(static_cast<std::size_t>(std::clamp(fmt_window_, 0, last)));
    if (win.width == 0 || win.height == 0) {
        return;
    }
    const BitmapFont* font = cache_.font("ASC08L.M08");
    const auto w = static_cast<std::int32_t>(win.width);
    const auto h = static_cast<std::int32_t>(win.height);
    canvas.fill_rect({0, 0, w, h}, 11);
    outline(canvas, {0, 0, w, h}, 0);

    const auto text_at = [&](const std::string& game_text, std::int32_t x, std::int32_t y, std::uint8_t color) {
        if (font != nullptr) {
            blit(canvas, render_text(*font, game_text, {.foreground = color, .background = kTextBackdrop}), {x, y},
                 kTextBackdrop);
        }
    };
    const auto text_width = [&](const std::string& s) {
        return font != nullptr ? static_cast<std::int32_t>(render_text(*font, s, {}).width) : 0;
    };
    std::map<char, std::size_t> skipped;
    for (const FmtRecord& r : win.records) {
        const auto& n = r.numbers;
        switch (r.kind) {
            case FmtKind::button:
            case FmtKind::title: {
                const render::Rect box{n[0], n[1], n[2], n[3]};
                const bool is_title = r.kind == FmtKind::title;
                canvas.fill_rect(box, is_title ? std::uint8_t{0xBF} : std::uint8_t{11});
                outline(canvas, box, 0);
                const bool centred = r.type == 'A' || r.type == 'B' || r.type == 'C' || r.type == 'D' || r.type == 'E';
                const std::int32_t tw = text_width(r.text);
                text_at(r.text, centred ? box.x + (box.w - tw) / 2 : box.x + 2, box.y + (box.h - 8) / 2, 0);
                break;
            }
            case FmtKind::corner_box: {
                const render::Rect box{n[0], n[1], n[2] - n[0] + 1, n[3] - n[1] + 1};
                outline(canvas, box, map_corner_color(n[4]));
                break;
            }
            case FmtKind::hit_box:
                outline(canvas, {n[0], n[1], n[2], n[3]}, 12);
                break;
            case FmtKind::text:
                text_at(r.text, n[0], n[1], 0);
                break;
            case FmtKind::picture:
            case FmtKind::graphic_strip:
            case FmtKind::glyphs:
            case FmtKind::unknown:
                ++skipped[r.type];
                break;
        }
    }
    for (const auto& [type, count] : skipped) {
        fmt_skipped_.push_back(std::format("{} x '{}' ({})", count, type, type == 'P' ? "picture" : "not drawn"));
    }
}

void Browser::label_canvas_text(render::Point at, const std::string& text, std::uint32_t color) const {
    if (where_.curvature > 0.0F) {  // the label follows the warped picture (#442)
        const render::Point w = render::logical_to_window(where_, at);
        ImGui::GetBackgroundDrawList()->AddText(
            ImVec2(static_cast<float>(w.x) / density_, static_cast<float>(w.y) / density_), color, text.c_str());
        return;
    }
    const auto scale = static_cast<float>(where_.scale);
    const ImVec2 pos((static_cast<float>(where_.dest.x) + static_cast<float>(at.x) * scale) / density_,
                     (static_cast<float>(where_.dest.y) + static_cast<float>(at.y) * scale) / density_);
    ImGui::GetBackgroundDrawList()->AddText(pos, color, text.c_str());
}

// ---------------------------------------------------------------- ImGui

void Browser::draw_ui(const platform::Window& window) {
    const render::Size pts = window.size();
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(ImVec2(panel_pts_, static_cast<float>(pts.h)));
    ImGui::Begin("Assets", nullptr,
                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
                     ImGuiWindowFlags_NoTitleBar);
    ImGui::TextUnformatted(data_.root().string().c_str());
    ImGui::Text("%zu assets (%s)", data_.files().size() - data_.count(AssetKind::other),
                data_.imported() ? "imported folder" : "plain folder");
    ImGui::InputTextWithHint("##filter", "filter by name", filter_.data(), filter_.size());
    draw_file_list();
    ImGui::Separator();
    draw_details();
    switch (view_) {
        case View::image:
        case View::sprites:
        case View::font:
        case View::layout:
            draw_palette_combo();
            break;
        case View::none:
        case View::messages:
        case View::sound:
            break;
    }
    switch (view_) {
        case View::sprites:
            draw_sprite_controls();
            break;
        case View::font:
            draw_font_controls();
            break;
        case View::layout:
            draw_layout_controls();
            break;
        case View::sound:
            draw_sound_controls();
            break;
        case View::none:
        case View::image:
        case View::messages:
            break;
    }
    draw_export();
    if (!cache_.errors().empty() && ImGui::CollapsingHeader("Load errors")) {
        for (const std::string& e : cache_.errors()) {
            ImGui::TextColored(kErrorColor, "%s", e.c_str());
            ImGui::Separator();
        }
    }
    ImGui::End();

    if (view_ == View::messages) {
        draw_messages();
    }
}

void Browser::draw_file_list() {
    const std::string filter = to_upper(filter_.data());
    ImGui::BeginChild("files", ImVec2(0, ImGui::GetContentRegionAvail().y * 0.42F), ImGuiChildFlags_Borders);
    std::string_view group;
    bool open = true;
    for (const AssetFile& f : data_.files()) {
        if (f.kind == AssetKind::other) {
            continue;
        }
        if (!filter.empty() && f.key.find(filter) == std::string::npos) {
            continue;
        }
        const std::string_view title = group_title(f.kind);
        if (title != group) {
            group = title;
            open = ImGui::CollapsingHeader(std::string{title}.c_str(), ImGuiTreeNodeFlags_DefaultOpen);
        }
        if (open && ImGui::Selectable(f.label().c_str(), selected_ == &f)) {
            OA4_LOG_INFO("viewer", "selected {}", f.path.string());
            select(&f);
        }
    }
    ImGui::EndChild();
}

void Browser::draw_details() {
    if (selected_ == nullptr) {
        ImGui::TextUnformatted("Nothing selected.");
        return;
    }
    ImGui::TextWrapped("%s - %s, %llu bytes", selected_->label().c_str(),
                       std::string{to_string(selected_->kind)}.c_str(),
                       static_cast<unsigned long long>(selected_->size));
    if (!info_.empty()) {
        ImGui::TextWrapped("%s", info_.c_str());
    }
    if (!error_.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, kErrorColor);
        ImGui::TextWrapped("%s", error_.c_str());
        ImGui::PopStyleColor();
    }
}

void Browser::draw_palette_combo() {
    const auto& list = cache_.palettes();
    const std::string current = palette_index_ < 0
                                    ? std::string{"image's own palette (CMAP)"}
                                    : list[std::min(static_cast<std::size_t>(palette_index_), list.size() - 1)].label;
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##palette", current.c_str())) {
        if (own_palette_ && ImGui::Selectable("image's own palette (CMAP)", palette_index_ < 0)) {
            palette_index_ = -1;
        }
        for (std::size_t i = 0; i < list.size(); ++i) {
            const bool is_selected = palette_index_ == static_cast<int>(i);
            if (ImGui::Selectable(list[i].label.c_str(), is_selected)) {
                palette_index_ = static_cast<int>(i);
            }
            if (is_selected) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
}

void Browser::draw_sprite_controls() {
    ImGui::Checkbox("half size (zoomed-out map)", &sprite_half_);
    if (sprite_half_) {
        ImGui::SameLine();
        bool parity = sprite_parity_ != 0;
        if (ImGui::Checkbox("row 0 first", &parity)) {
            sprite_parity_ = parity ? 1 : 0;
        }
    }
    ImGui::Checkbox("index 0 transparent (hypothesis)", &sprite_transparent_);
    ImGui::SliderInt("cell colour", &sprite_bg_, 0, 255);
    ImGui::SliderInt("first row", &sprite_first_row_, 0, kSpriteRows - kGridRows);
    ImGui::InputInt("sprite id", &sprite_selected_);
    sprite_selected_ = std::clamp(sprite_selected_, 0, static_cast<int>(kSpriteCount) - 1);
    const auto id = static_cast<std::size_t>(sprite_selected_);
    if (const TileDirectory* dir = cache_.tile_directory()) {
        const SpriteEntry& e = dir->entry(id);
        ImGui::Text("id %zu (0x%zX), sheet T%02zu entry %zu", id, id, TileDirectory::sheet_of(id) + 1,
                    id % kSpritesPerSheet);
        ImGui::Text("offset 0x%X, y offset %u, height %u", e.offset, static_cast<unsigned>(e.y_offset),
                    static_cast<unsigned>(e.height));
        if (sprite_half_) {
            ImGui::Text("half: y offset %u, height %u", (e.y_offset + 1U) / 2U, e.height / 2U);
        }
    }
    if (sprite_failures_ != 0) {
        ImGui::TextColored(kErrorColor, "%zu sprites failed to load", sprite_failures_);
    }
    ImGui::TextUnformatted("click a cell or scroll the mouse wheel over the picture");
    // Labels on the picture: sprite ids.
    for (std::int32_t row = 0; row < kGridRows; ++row) {
        for (std::int32_t col = 0; col < kGridCols; ++col) {
            const std::int32_t cell = (sprite_first_row_ + row) * kGridCols + col;
            if (cell >= static_cast<std::int32_t>(kSpriteCount) || sprites_.empty()) {
                continue;
            }
            const SpriteCell& sc = sprites_[static_cast<std::size_t>(cell)];
            const bool empty = !sc.ok || sc.full.image.height == 0;
            label_canvas_text({col * kCellW + 2, row * kCellH + 36}, std::format("{}", cell), empty ? kGrey : kWhite);
        }
    }
}

void Browser::draw_font_controls() {
    ImGui::SliderInt("text colour", &font_fg_, 0, 255);
    ImGui::SliderInt("cell colour", &font_bg_, 0, 255);
    ImGui::InputText("test text", test_text_.data(), test_text_.size());
    ImGui::TextWrapped("The font has no lower case; a-z are drawn as capitals, umlauts as the game's own glyphs.");
    if (!font_) {
        return;
    }
    const std::int32_t cell_h = font_cell_height(*font_);
    std::int32_t bottom = 0;
    for (std::size_t g = 0; g < font_->glyph_count(); ++g) {
        const auto col = static_cast<std::int32_t>(g % 16);
        const auto row = static_cast<std::int32_t>(g / 16);
        const std::int32_t y = 4 + row * cell_h;
        label_canvas_text({col * kCellW + 8, y + static_cast<std::int32_t>(font_->cell_height()) + 2},
                          std::format("{:02X}", g + BitmapFont::kFirstCode), font_->glyph_empty(g) ? kGrey : kWhite);
        bottom = y + static_cast<std::int32_t>(font_->cell_height());
    }
    label_canvas_text({16, bottom + 24}, "test text with this font:", kWhite);
}

void Browser::draw_layout_controls() {
    if (!fmt_) {
        return;
    }
    ImGui::TextUnformatted("Window list (preview: boxes and 8-pixel text, approximate colours)");
    ImGui::BeginChild("windows", ImVec2(0, 150), ImGuiChildFlags_Borders);
    for (std::size_t i = 0; i < fmt_->windows().size(); ++i) {
        const FmtWindow& w = fmt_->windows()[i];
        const std::string label =
            std::format("{:>2}  id {:03}  {:>3} x {:<3}  {} records", i, w.id, w.width, w.height, w.records.size());
        if (ImGui::Selectable(label.c_str(), fmt_window_ == static_cast<int>(i))) {
            fmt_window_ = static_cast<int>(i);
        }
    }
    ImGui::EndChild();
    if (!fmt_skipped_.empty()) {
        ImGui::TextUnformatted("not drawn in this window:");
        for (const std::string& s : fmt_skipped_) {
            ImGui::BulletText("%s", s.c_str());
        }
    }
    if (cache_.font("ASC08L.M08") == nullptr) {
        ImGui::TextColored(kErrorColor, "ASC08L.M08 missing: no text in the preview");
    }
}

void Browser::draw_sound_controls() {
    if (ImGui::Button("Play")) {
        play_sound();
    }
    ImGui::SameLine();
    if (ImGui::Button("Stop")) {
        stop_sound();
    }
    if (audio_ != nullptr) {
        ImGui::Text("%zu samples still queued", audio_->queued_samples());
        float volume = audio_->volume();
        if (ImGui::SliderFloat("volume", &volume, 0.0F, 1.0F)) {
            audio_->set_volume(volume);
        }
    } else {
        ImGui::TextUnformatted("no audio output");
    }
}

void Browser::draw_messages() {
    ImGui::SetNextWindowPos(
        ImVec2(static_cast<float>(where_.dest.x) / density_, static_cast<float>(where_.dest.y) / density_));
    ImGui::SetNextWindowSize(
        ImVec2(static_cast<float>(where_.dest.w) / density_, static_cast<float>(where_.dest.h) / density_));
    ImGui::Begin("Texts", nullptr,
                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
                     ImGuiWindowFlags_NoTitleBar);
    if (messages_ &&
        ImGui::BeginTable("messages", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Borders)) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 40.0F);
        ImGui::TableSetupColumn("prefix", ImGuiTableColumnFlags_WidthFixed, 50.0F);
        ImGui::TableSetupColumn("text (UTF-8)");
        ImGui::TableHeadersRow();
        for (std::size_t i = 0; i < messages_->records().size(); ++i) {
            const MessageRecord& r = messages_->records()[i];
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::Text("%zu", i);
            ImGui::TableNextColumn();
            ImGui::Text("%u%u", static_cast<unsigned>(r.prefix1), static_cast<unsigned>(r.prefix2));
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(game_text_to_utf8(r.text).c_str());
        }
        ImGui::EndTable();
    }
    ImGui::End();
}

void Browser::draw_export() {
    if (selected_ == nullptr || view_ == View::none || view_ == View::messages) {
        return;
    }
    ImGui::Separator();
    ImGui::InputTextWithHint("##export", "export folder (empty = export off)", export_dir_.data(), export_dir_.size());
    ImGui::BeginDisabled(export_dir_[0] == '\0');
    if (ImGui::Button(view_ == View::sound ? "Export WAV" : "Export PNG")) {
        export_current();
    }
    ImGui::EndDisabled();
    if (!export_status_.empty()) {
        ImGui::SameLine();
        ImGui::TextWrapped("%s", export_status_.c_str());
    }
}

bool Browser::export_current(const std::string& suffix) {
    try {
        const std::filesystem::path dir{std::string{export_dir_.data()}};
        std::filesystem::create_directories(dir);
        const std::string stem = selected_->stem() + suffix;
        std::filesystem::path out;
        if (view_ == View::sound) {
            if (!sound_) {
                sound_ = cache_.sound(*selected_);
            }
            out = dir / (stem + ".wav");
            write_wav(out, *sound_);
        } else if (view_ == View::image) {
            out = dir / (stem + ".png");
            write_png_indexed(out, image_, current_palette());
        } else if (canvas_ != nullptr) {
            out = dir / (stem + "-preview.png");
            write_png_indexed(out, to_image(*canvas_), current_palette());
        } else {
            return false;
        }
        export_status_ = "wrote " + out.string();
        OA4_LOG_INFO("viewer", "{}", export_status_);
        return true;
    } catch (const std::exception& e) {
        export_status_ = std::string{"export failed: "} + e.what();
        OA4_LOG_ERROR("viewer", "{}", export_status_);
        return false;
    }
}

std::size_t Browser::export_all(const std::filesystem::path& dir, std::size_t& failed) {
    OA4_LOG_SCOPE("Browser::export_all", "dir={}", dir.string());
    const std::string dir_text = dir.string();
    if (dir_text.size() >= export_dir_.size()) {
        throw std::runtime_error("export folder path is too long (" + std::to_string(dir_text.size()) + " characters)");
    }
    std::ranges::copy(dir_text, export_dir_.begin());
    export_dir_[dir_text.size()] = '\0';
    render::Framebuffer8 canvas(kCanvasSize);
    canvas_ = &canvas;
    std::size_t written = 0;
    for (const AssetFile& f : data_.files()) {
        if (f.kind == AssetKind::other || f.kind == AssetKind::sound_voc || f.kind == AssetKind::sound_flac ||
            f.kind == AssetKind::messages_dial || f.kind == AssetKind::messages_pname) {
            continue;
        }
        select(&f);
        if (view_ == View::none) {
            ++failed;  // the load error is already logged and in error_
            continue;
        }
        if (view_ == View::layout && fmt_) {
            for (std::size_t w = 0; w < fmt_->windows().size(); ++w) {
                if (fmt_->windows()[w].width == 0) {
                    continue;
                }
                fmt_window_ = static_cast<int>(w);
                draw_canvas(canvas);
                (export_current(std::format("-w{:02}", w)) ? written : failed)++;
            }
            continue;
        }
        draw_canvas(canvas);
        (export_current() ? written : failed)++;
    }
    canvas_ = nullptr;
    return written;
}

}  // namespace oa4::viewer
