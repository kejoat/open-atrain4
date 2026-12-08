#include "oa4/ui/desktop.hpp"

#include <string>
#include <vector>

#include "oa4/core/log.hpp"

namespace oa4::ui {

Desktop::Desktop(render::Framebuffer8& framebuffer, const UiResources& resources, CursorImage cursor_image)
    : canvas_(framebuffer),
      cursor_(cursor_image),
      res_(resources),
      fmt_(*resources.fmt, resources.fonts, resources.tile_pictures) {
    cursor_.move(framebuffer, input_.position());
}

void Desktop::set_texts(const formats::A4Fmt* fmt, const formats::MessageTable* dial,
                        const formats::MessageTable* pname) {
    if (fmt == nullptr) {
        OA4_LOG_ERROR("ui", "Desktop::set_texts without A4.FMT; the texts stay as they are");
        return;
    }
    res_.fmt = fmt;
    res_.dial = dial;
    res_.pname = pname;
    fmt_ = FmtRenderer(*fmt, res_.fonts, res_.tile_pictures);
}

DrawnWindow Desktop::open_window(std::uint32_t id, std::int32_t x, std::int32_t y) {
    return open_window(id, x, y, window_defaults);
}

DrawnWindow Desktop::open_window(std::uint32_t id, std::int32_t x, std::int32_t y, const FmtDrawOptions& options) {
    OA4_LOG_SCOPE("Desktop::open_window", "id={} at={},{}", id, x, y);
    const CursorPause pause(*this);
    hover_.clear(canvas_);
    const auto& w = res_.fmt->window(id);
    stack_.save(canvas_, static_cast<std::int32_t>(id), x, y, static_cast<std::int32_t>(w.width),
                static_cast<std::int32_t>(w.height));
    return fmt_.draw(canvas_, id, x, y, options);
}

DrawnWindow Desktop::open_window(const formats::FmtWindow& window, std::int32_t x, std::int32_t y) {
    return open_window(window, x, y, window_defaults);
}

DrawnWindow Desktop::open_window(const formats::FmtWindow& window, std::int32_t x, std::int32_t y,
                                 const FmtDrawOptions& options) {
    OA4_LOG_SCOPE("Desktop::open_window", "built window id={} {}x{} at={},{}", window.id, window.width, window.height,
                  x, y);
    const CursorPause pause(*this);
    hover_.clear(canvas_);
    stack_.save(canvas_, static_cast<std::int32_t>(window.id), x, y, static_cast<std::int32_t>(window.width),
                static_cast<std::int32_t>(window.height));
    const formats::A4Fmt one(std::vector<formats::FmtWindow>{window});
    const FmtRenderer renderer(one, res_.fonts, res_.tile_pictures);
    DrawnWindow drawn = renderer.draw(canvas_, 0, x, y, options);
    drawn.id = window.id;
    return drawn;
}

void Desktop::close_window(std::uint32_t id, std::int32_t x, std::int32_t y) {
    const CursorPause pause(*this);
    hover_.clear(canvas_);
    stack_.restore(canvas_, static_cast<std::int32_t>(id), x, y);
}

bool Desktop::draw_picture(std::string_view file_name, std::int32_t x, std::int32_t y, std::int32_t save_id) {
    const formats::IndexedImage* image = res_.pictures != nullptr ? res_.pictures->picture(file_name) : nullptr;
    if (image == nullptr) {
        OA4_LOG_ERROR("ui", "picture {} is not available (draw at {},{})", std::string{file_name}, x, y);
        return false;
    }
    draw_image(*image, x, y, save_id);
    return true;
}

void Desktop::draw_image(const formats::IndexedImage& image, std::int32_t x, std::int32_t y, std::int32_t save_id) {
    const CursorPause pause(*this);
    hover_.clear(canvas_);
    if (save_id >= 0) {
        stack_.save(canvas_, save_id, x, y, static_cast<std::int32_t>(image.width),
                    static_cast<std::int32_t>(image.height));
    }
    canvas_.picture(image, x, y);
}

PollResult Desktop::poll(const PollArgs& args) {
    PollResult result = input_.poll(args);
    const CursorPause pause(*this);
    cursor_.move(canvas_.framebuffer(), input_.position());
    if (hover_hold_ && *hover_hold_ != input_.position()) {
        hover_hold_.reset();
    }
    if (!hover_hold_) {
        hover_.update(canvas_, result.hover, pause.was_visible());
    }
    if (result.code != 0 && result.hover &&
        ((result.hover->flags & kFlagReportInverted) != 0) == args.report_on_press) {
        hover_.clear(canvas_);
    }
    return result;
}

}  // namespace oa4::ui
