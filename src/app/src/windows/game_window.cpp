#include "oa4/app/windows/game_window.hpp"

#include <cstdlib>

#include "oa4/app/news_notices.hpp"
#include "oa4/app/session.hpp"
#include "oa4/app/windows/system_services.hpp"
#include "oa4/core/log.hpp"

namespace oa4::app {

Step GameWindow::on_event(WindowContext& /*ctx*/, std::uint16_t code) {
    OA4_LOG_TRACE("app", "window event {:#x} ignored", code);
    return Step::keep;
}

Step GameWindow::on_wheel(WindowContext& ctx, int notches, render::Point /*at*/) {
    if (!wheel_codes_ || notches == 0) {
        return Step::keep;
    }
    const std::uint16_t code = (*wheel_codes_)[notches > 0 ? 0 : 1];
    const int dir = notches > 0 ? -1 : 1;
    // The Classic canvas is the original's behaviour: the wheel only scrolls there.
    SystemServices* sys = ctx.system();
    const bool select = sys == nullptr || !sys->settings().extras.classic_canvas;
    for (int i = 0; i < std::abs(notches); ++i) {
        if (select && !wheel_can_scroll(ctx, dir)) {
            if (!wheel_select(ctx, dir)) {
                break;  // first / last entry reached
            }
            continue;
        }
        if (on_event(ctx, code) == Step::close) {
            return Step::close;
        }
    }
    return Step::keep;
}

bool GameWindow::wheel_can_scroll(WindowContext& /*ctx*/, int /*dir*/) {
    return true;
}

bool GameWindow::wheel_select(WindowContext& /*ctx*/, int /*dir*/) {
    return false;
}

void GameWindow::on_day(WindowContext& /*ctx*/) {}

void GameWindow::on_hour(WindowContext& /*ctx*/) {}

void GameWindow::on_map_redrawn(WindowContext& /*ctx*/) {}

void GameWindow::on_map_part_redrawn(WindowContext& /*ctx*/, render::Rect /*part*/) {}

void GameWindow::panel_event(WindowContext& ctx, std::uint16_t code) {
    ctx.tool_panel_event(code);
}

Step GameWindow::retrigger(WindowContext& /*ctx*/) {
    return Step::keep;
}

Step GameWindow::on_resume(WindowContext& /*ctx*/) {
    return Step::keep;
}

void GameWindow::on_screen_redraw(WindowContext& /*ctx*/) {}

const sim::transport::Network* WindowContext::network() {
    const GameSession* s = session();
    return s != nullptr ? s->network() : nullptr;
}

const sim::GameState* WindowContext::game_state() {
    const GameSession* s = session();
    return s != nullptr ? &s->state() : nullptr;
}

const VehicleTexts& WindowContext::vehicle_texts() const {
    static const VehicleTexts none;
    return none;
}

void WindowContext::message_buffer(std::uint32_t ds, std::string_view arg) {
    GameSession* s = session();
    if (s == nullptr) {
        return;
    }
    const std::string format = exe_text(ds);
    if (format.empty()) {
        OA4_LOG_DEBUG("app", "no EXE text at DS:{:#06x}: the message buffer is not written", ds);
        return;
    }
    s->message_text(fill_exe_format(format, arg));
}

void GameWindow::on_poll(WindowContext& /*ctx*/) {}

std::optional<int> GameWindow::on_level_wheel(WindowContext& /*ctx*/, int /*dir*/) {
    return std::nullopt;
}

std::optional<int> GameWindow::on_build_height(WindowContext& /*ctx*/, int /*dir*/) {
    return std::nullopt;
}

void GameWindow::close(WindowContext& ctx) {
    close_fmt_windows(ctx);
}

ui::DrawnWindow GameWindow::draw_fmt(WindowContext& ctx, std::uint32_t id, render::Point at, std::int32_t hit_base) {
    ui::Desktop& desk = ctx.desktop();
    ui::FmtDrawOptions options = desk.window_defaults;
    options.satellite_stage = ctx.satellite_stage();
    options.hit_base = hit_base;
    options.hit_origin = offset_;
    ui::DrawnWindow drawn = desk.open_window(id, at.x, at.y, options);
    drawn_.push_back({.id = id, .at = at, .rect = drawn.rect});
    tables_.push_back(drawn.hits);
    OA4_LOG_DEBUG("app", "A4.FMT window {} at {},{}: {} hit boxes from id {}, {} records skipped", id, at.x, at.y,
                  drawn.hits.empty() ? 0 : drawn.hits.size() - 1, 1000 + hit_base, drawn.skipped_records);
    return drawn;
}

ui::DrawnWindow GameWindow::draw_fmt(WindowContext& ctx, const formats::FmtWindow& window, render::Point at,
                                     std::int32_t hit_base) {
    ui::Desktop& desk = ctx.desktop();
    ui::FmtDrawOptions options = desk.window_defaults;
    options.satellite_stage = ctx.satellite_stage();
    options.hit_base = hit_base;
    options.hit_origin = offset_;
    ui::DrawnWindow drawn = desk.open_window(window, at.x, at.y, options);
    drawn_.push_back({.id = window.id, .at = at, .rect = drawn.rect});
    tables_.push_back(drawn.hits);
    OA4_LOG_DEBUG("app", "built window {} at {},{}: {} hit boxes", window.id, at.x, at.y,
                  drawn.hits.empty() ? 0 : drawn.hits.size() - 1);
    return drawn;
}

std::vector<render::Rect> GameWindow::drawn_rects() const {
    std::vector<render::Rect> out;
    out.reserve(drawn_.size());
    for (const Drawn& d : drawn_) {
        out.push_back(d.rect);
    }
    return out;
}

void GameWindow::close_fmt_windows(WindowContext& ctx) {
    ui::Desktop& desk = ctx.desktop();
    for (auto it = drawn_.rbegin(); it != drawn_.rend(); ++it) {
        desk.close_window(it->id, it->at.x, it->at.y);
    }
    drawn_.clear();
    tables_.clear();
}

}  // namespace oa4::app
