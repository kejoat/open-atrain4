#include "oa4/app/windows/game_window.hpp"

#include "oa4/core/log.hpp"

namespace oa4::app {

Step GameWindow::on_event(WindowContext& /*ctx*/, std::uint16_t code) {
    OA4_LOG_TRACE("app", "window event {:#x} ignored", code);
    return Step::keep;
}

void GameWindow::on_day(WindowContext& /*ctx*/) {}

void GameWindow::on_hour(WindowContext& /*ctx*/) {}

void GameWindow::on_map_redrawn(WindowContext& /*ctx*/) {}

Step GameWindow::retrigger(WindowContext& /*ctx*/) {
    return Step::keep;
}

Step GameWindow::on_resume(WindowContext& /*ctx*/) {
    return Step::keep;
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
    drawn_.push_back({.id = id, .at = at});
    tables_.push_back(drawn.hits);
    OA4_LOG_DEBUG("app", "A4.FMT window {} at {},{}: {} hit boxes from id {}, {} records skipped", id, at.x, at.y,
                  drawn.hits.empty() ? 0 : drawn.hits.size() - 1, 1000 + hit_base, drawn.skipped_records);
    return drawn;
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
