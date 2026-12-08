#pragma once
// The window system's shared state: framebuffer canvas, software cursor, hover highlight, background stack, input
// router and the A4.FMT renderer. Every drawing call hides the cursor first and restores it afterwards.
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "oa4/formats/indexed_image.hpp"
#include "oa4/formats/texts.hpp"
#include "oa4/ui/canvas.hpp"
#include "oa4/ui/cursor.hpp"
#include "oa4/ui/fmt_window.hpp"
#include "oa4/ui/hover.hpp"
#include "oa4/ui/input.hpp"
#include "oa4/ui/window_stack.hpp"

namespace oa4::ui {

// Supplies the game's pictures by file name ("MENUSYS2.256"); nullptr when the file is missing.
class PictureSource {
public:
    PictureSource() = default;
    PictureSource(const PictureSource&) = delete;
    PictureSource& operator=(const PictureSource&) = delete;
    virtual ~PictureSource() = default;
    [[nodiscard]] virtual const formats::IndexedImage* picture(std::string_view file_name) = 0;
    // The bytes of a small data file of the game folder (e.g. BRAND.DAT, the company names of the Börse); empty when
    // the file is missing or the source has no files.
    [[nodiscard]] virtual std::vector<std::uint8_t> data_file(std::string_view /*file_name*/) { return {}; }
};

struct UiResources {
    const formats::A4Fmt* fmt = nullptr;
    FmtFonts fonts;
    const formats::MessageTable* dial = nullptr;   // DIALH.TXT
    const formats::MessageTable* pname = nullptr;  // PNAME.TXT
    PictureSource* pictures = nullptr;
    TilePictures* tile_pictures = nullptr;  // the I / J map pictures (ui.md 2.10); null: plain grey boxes
};

class Desktop {
public:
    Desktop(render::Framebuffer8& framebuffer, const UiResources& resources, CursorImage cursor_image);

    [[nodiscard]] Canvas& canvas() noexcept { return canvas_; }
    [[nodiscard]] SoftwareCursor& cursor() noexcept { return cursor_; }
    [[nodiscard]] InputRouter& input() noexcept { return input_; }
    [[nodiscard]] BackgroundStack& stack() noexcept { return stack_; }
    [[nodiscard]] HoverHighlight& hover() noexcept { return hover_; }
    [[nodiscard]] const UiResources& resources() const noexcept { return res_; }
    // Swaps A4.FMT and the message tables, e.g. for the original texts in the menu language (#169). Windows drawn
    // before keep what they drew; `fmt` must not be null and everything must outlive the desktop.
    void set_texts(const formats::A4Fmt* fmt, const formats::MessageTable* dial, const formats::MessageTable* pname);
    [[nodiscard]] const FmtRenderer& fmt() const noexcept { return fmt_; }
    [[nodiscard]] std::int32_t screen_width() const noexcept { return canvas_.framebuffer().width(); }
    // The part of the canvas that stands for the original's screen where a message box opens (x = its right edge -
    // 416, y 336, the wait table at its top-left): the whole canvas, or the centred 640x480 area while a full-screen
    // screen is shown alone (Modern on a wider canvas: Börse, news pictures).
    void set_screen_area(std::optional<render::Rect> area) noexcept { screen_area_ = area; }
    [[nodiscard]] render::Rect screen_area() const noexcept {
        return screen_area_.value_or(render::Rect{0, 0, canvas_.framebuffer().width(), canvas_.framebuffer().height()});
    }

    // Draws the window with its background saved under `id` (hover removed, cursor hidden meanwhile).
    DrawnWindow open_window(std::uint32_t id, std::int32_t x, std::int32_t y);
    DrawnWindow open_window(std::uint32_t id, std::int32_t x, std::int32_t y, const FmtDrawOptions& options);
    // A window built in memory (e.g. a grown list window): drawn like window `window.id` of A4.FMT, its background
    // saved under that id, so close_window(window.id, x, y) restores it.
    DrawnWindow open_window(const formats::FmtWindow& window, std::int32_t x, std::int32_t y);
    DrawnWindow open_window(const formats::FmtWindow& window, std::int32_t x, std::int32_t y,
                            const FmtDrawOptions& options);
    // Options of the one-argument open_window (satellite stage, bar clip); the game state sets them.
    FmtDrawOptions window_defaults;
    // Restores the background saved by open_window.
    void close_window(std::uint32_t id, std::int32_t x, std::int32_t y);
    // Opaque picture by file name; false (logged) when it is missing. Optionally saves the background under `save_id`.
    bool draw_picture(std::string_view file_name, std::int32_t x, std::int32_t y, std::int32_t save_id = -1);
    // The same for a picture in memory (e.g. the composed System menu).
    void draw_image(const formats::IndexedImage& image, std::int32_t x, std::int32_t y, std::int32_t save_id = -1);

    // Polls the input router, moves the software cursor to the mouse position and updates the hover highlight.
    PollResult poll(const PollArgs& args);

    // Classic (#258): after a click redraws a window under the resting pointer, the original shows no hover highlight
    // until the pointer moves; the poll leaves it off while the pointer stays where it is.
    void hold_hover_until_move() { hover_hold_ = input_.position(); }

    void show_cursor() { cursor_.show(canvas_.framebuffer()); }
    void hide_cursor() { cursor_.hide(canvas_.framebuffer()); }

private:
    Canvas canvas_;
    SoftwareCursor cursor_;
    HoverHighlight hover_;
    BackgroundStack stack_;
    InputRouter input_;
    UiResources res_;
    FmtRenderer fmt_;
    std::optional<render::Rect> screen_area_;
    std::optional<render::Point> hover_hold_;
};

// Hides the cursor for the scope and puts it back as it was.
class CursorPause {
public:
    explicit CursorPause(Desktop& desktop) : desktop_(desktop), was_visible_(desktop.cursor().visible()) {
        desktop_.hide_cursor();
    }
    CursorPause(const CursorPause&) = delete;
    CursorPause& operator=(const CursorPause&) = delete;
    [[nodiscard]] bool was_visible() const noexcept { return was_visible_; }
    ~CursorPause() {
        if (was_visible_) {
            desktop_.show_cursor();
        }
    }

private:
    Desktop& desktop_;
    bool was_visible_;
};

}  // namespace oa4::ui
