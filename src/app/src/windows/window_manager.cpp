#include "oa4/app/windows/window_manager.hpp"

#include <algorithm>
#include <utility>

#include "oa4/core/log.hpp"
#include "oa4/ui/desktop.hpp"
#include "oa4/ui/input.hpp"

namespace oa4::app {

namespace {

// Every window callback paints (open, events, refreshes, close): the software pointer stays hidden meanwhile, so its
// save-under never keeps pixels the callback replaced (pointer imprint, issue #60).
template <class F>
decltype(auto) paused(WindowContext& ctx, F&& body) {
    const ui::CursorPause pause(ctx.desktop());
    return body();
}

}  // namespace

bool table_reports(const ui::HitTable& table, std::uint16_t code) noexcept {
    for (const ui::HitEntry& e : table) {
        if (e.kind == ui::kHitEnd) {
            break;
        }
        if (e.kind == ui::kHitAbsolute || e.kind == ui::kHitOffset) {
            if (e.id == code) {
                return true;
            }
        } else if (e.kind >= ui::kHitGridMin) {
            const std::int32_t first = e.kind + 246;
            if (code >= first && code < first + e.rows * e.columns) {
                return true;
            }
        }
    }
    return false;
}

bool WindowManager::open(WindowContext& ctx, const WindowEntry& entry) {
    OA4_LOG_SCOPE("WindowManager::open", "name={} event={:#x} fmt={} open={}", entry.name, entry.event, entry.fmt_id,
                  open_.size());
    for (std::size_t i = 0; i < open_.size(); ++i) {
        if (open_[i].entry == &entry && !open_[i].window->modal()) {
            GameWindow* window = open_[i].window.get();
            if (paused(ctx, [&] { return window->retrigger(ctx); }) == Step::close) {
                close_at(ctx, i);
                return false;
            }
            if (entry.trigger == Trigger::tool) {
                ctx.tool_chosen(static_cast<int>(entry.event) - 0x100);  // the event runs the price check again
            }
            return true;
        }
    }
    if (entry.open_command) {
        // ui.md 8.4: opening the window changes the game state; a command keeps journals and replays identical.
        const sim::cmd::Result r = ctx.issue(*entry.open_command);
        if (!r.ok()) {
            OA4_LOG_WARN("app", "window '{}': opening command {} -> {}", entry.name,
                         sim::cmd::name(*entry.open_command), sim::cmd::reason_name(r.reason));
        }
    }
    if (entry.make == nullptr) {
        OA4_LOG_ERROR("app", "window '{}' has no factory; not opened", entry.name);
        return false;
    }
    std::unique_ptr<GameWindow> made = entry.make(entry);
    if (!made) {
        OA4_LOG_ERROR("app", "window '{}': the factory returned nothing; not opened", entry.name);
        return false;
    }
    GameWindow* window = made.get();
    open_.push_back({.entry = &entry, .window = std::move(made), .wait_release = ctx.desktop().input().left_down()});
    if (paused(ctx, [&] { return window->open(ctx); }) == Step::close) {
        // Closed at once: restore what it drew (usually nothing); the map was not covered.
        const std::size_t i = index_of(window);
        if (i < open_.size()) {
            Open gone = std::move(open_[i]);
            open_.erase(open_.begin() + static_cast<std::ptrdiff_t>(i));
            paused(ctx, [&] { gone.window->close(ctx); });
        }
        OA4_LOG_DEBUG("app", "window '{}' closed at once", entry.name);
        return false;
    }
    if (window->shrinks_map_view()) {
        ctx.view_bounds_changed();
    }
    if (entry.trigger == Trigger::tool) {
        ctx.tool_chosen(static_cast<int>(entry.event) - 0x100);
    }
    OA4_LOG_INFO("app", "window '{}' open ({} {}, {} open)", entry.name, window->modal() ? "modal" : "non-modal",
                 entry.fmt_id, open_.size());
    return true;
}

bool WindowManager::modal_open() const noexcept {
    for (const Open& o : open_) {
        if (o.window->modal()) {
            return true;
        }
    }
    return false;
}

std::vector<std::string_view> WindowManager::names() const {
    std::vector<std::string_view> out;
    out.reserve(open_.size());
    for (const Open& o : open_) {
        out.push_back(o.entry->name);
    }
    return out;
}

std::size_t WindowManager::index_of(const GameWindow* window) const noexcept {
    for (std::size_t i = 0; i < open_.size(); ++i) {
        if (open_[i].window.get() == window) {
            return i;
        }
    }
    return open_.size();
}

void WindowManager::update(WindowContext& ctx) {
    std::size_t top = open_.size();
    while (top > 0 && !open_[top - 1].window->modal()) {
        --top;
    }
    if (top == 0) {
        return;
    }
    GameWindow* window = open_[top - 1].window.get();
    const ui::InputRouter& in = ctx.desktop().input();
    if (open_[top - 1].wait_release && (!in.left_down() || in.left_pressed_pending())) {
        open_[top - 1].wait_release = false;
        OA4_LOG_TRACE("app", "window '{}': the opening click is over", open_[top - 1].entry->name);
    }
    const bool wait_release = open_[top - 1].wait_release;
    if (!in.left_down() && !in.left_pressed_pending()) {
        open_[top - 1].panel_down = false;
    }
    if (!wait_release) {
        paused(ctx, [&] { window->on_poll(ctx); });
    }
    std::vector<const ui::HitTable*> tables;
    for (const ui::HitTable& t : window->hit_tables()) {
        tables.push_back(&t);
    }
    // Better menus (#114): the left menu stays live under a tool window that stands beside it.
    std::vector<const ui::HitTable*> menu;
    if (window->passes_menu_clicks() && ctx.better_menus()) {
        collect_menu_tables(menu);
        ctx.menu_tables(menu);
        tables.insert(tables.end(), menu.begin(), menu.end());
    }
    // #245: a map tool keeps the right panel (pad, satellite, vehicle numbers) alive, as the original's panel handler
    // runs during a tool. The tool's own boxes come first and win where they overlap.
    std::vector<const ui::HitTable*> panel;
    if (window->passes_panel_events()) {
        ctx.panel_tables(panel);
        collect_panel_tables(panel);
        tables.insert(tables.end(), panel.begin(), panel.end());
    }
    const render::Point offset = window->hit_offset();
    const ui::PollResult r = ctx.desktop().poll(
        {.dx = offset.x, .dy = offset.y, .report_on_press = window->report_on_press(), .tables = tables});
    std::uint16_t code = r.code;
    if (code == 0 && r.enter && !wait_release && ctx.modern_ui()) {
        code = window->enter_confirm_code();  // Modern: Enter confirms a dialog; Classic only clicks at the mouse
    }
    if (code == 0) {
        return;
    }
    if (!menu.empty() && !wait_release && code != ui::event::escape) {
        const bool own =
            std::ranges::any_of(window->hit_tables(), [&](const ui::HitTable& t) { return table_reports(t, code); });
        const bool menu_cell =
            std::ranges::any_of(menu, [&](const ui::HitTable* t) { return table_reports(*t, code); });
        if (!own && menu_cell) {
            OA4_LOG_DEBUG("app", "window '{}': menu click {:#x} closes it", open_[top - 1].entry->name, code);
            close_at(ctx, top - 1);
            ctx.menu_click(code);
            return;
        }
    }
    if (window->passes_panel_events() && !wait_release && code != ui::event::escape &&
        !std::ranges::any_of(window->hit_tables(), [&](const ui::HitTable& t) { return table_reports(t, code); }) &&
        ctx.tool_panel_accepts(code)) {
        OA4_LOG_DEBUG("app", "window '{}': right-panel event {:#x} runs, the tool stays open",
                      open_[top - 1].entry->name, code);
        // One action per press, like the map click: the held poll repeats the event while the button is down.
        if (!open_[top - 1].panel_down) {
            open_[top - 1].panel_down = in.left_down();
            paused(ctx, [&] { window->panel_event(ctx, code); });
        }
        return;
    }
    if (wait_release && code != ui::event::escape) {
        return;  // held-mode entries would otherwise report the opening click (a tool picture under the cursor)
    }
    if ((code == ui::event::escape && !window->captures_escape()) || window->close_rule() == CloseRule::any_event) {
        OA4_LOG_DEBUG("app", "window '{}': event {:#x} closes it", open_[top - 1].entry->name, code);
        close_at(ctx, top - 1);
        return;
    }
    if (paused(ctx, [&] { return window->on_event(ctx, code); }) == Step::close) {
        if (const std::size_t i = index_of(window); i < open_.size()) {
            close_at(ctx, i);
        }
    }
}

bool WindowManager::wheel(WindowContext& ctx, int notches, render::Point at) {
    for (std::size_t i = open_.size(); i-- > 0;) {
        GameWindow* window = open_[i].window.get();
        if (!window->modal()) {
            continue;
        }
        if (paused(ctx, [&] { return window->on_wheel(ctx, notches, at); }) == Step::close) {
            if (const std::size_t at_index = index_of(window); at_index < open_.size()) {
                close_at(ctx, at_index);
            }
        }
        return true;
    }
    return false;
}

std::optional<int> WindowManager::level_wheel(WindowContext& ctx, int dir) {
    for (std::size_t i = open_.size(); i-- > 0;) {
        GameWindow* window = open_[i].window.get();
        if (window->modal()) {
            return paused(ctx, [&] { return window->on_level_wheel(ctx, dir); });
        }
    }
    return std::nullopt;
}

std::optional<int> WindowManager::build_height(WindowContext& ctx, int dir) {
    for (std::size_t i = open_.size(); i-- > 0;) {
        GameWindow* window = open_[i].window.get();
        if (window->modal()) {
            return paused(ctx, [&] { return window->on_build_height(ctx, dir); });
        }
    }
    return std::nullopt;
}

void WindowManager::collect_tables(std::vector<const ui::HitTable*>& out) const {
    for (const Open& o : open_) {
        if (!o.window->modal()) {
            for (const ui::HitTable& t : o.window->hit_tables()) {
                out.push_back(&t);
            }
        }
    }
}

void WindowManager::collect_menu_tables(std::vector<const ui::HitTable*>& out) const {
    for (const Open& o : open_) {
        if (!o.window->modal() && o.entry->trigger == Trigger::left_panel) {
            for (const ui::HitTable& t : o.window->hit_tables()) {
                out.push_back(&t);
            }
        }
    }
}

void WindowManager::collect_panel_tables(std::vector<const ui::HitTable*>& out) const {
    for (const Open& o : open_) {
        if (!o.window->modal() && o.window->on_right_panel()) {
            for (const ui::HitTable& t : o.window->hit_tables()) {
                out.push_back(&t);
            }
        }
    }
}

bool WindowManager::panel_reports(std::uint16_t code) const {
    for (const Open& o : open_) {
        if (!o.window->modal() && o.window->on_right_panel() &&
            std::ranges::any_of(o.window->hit_tables(),
                                [&](const ui::HitTable& t) { return table_reports(t, code); })) {
            return true;
        }
    }
    return false;
}

bool WindowManager::offer_panel(WindowContext& ctx, std::uint16_t code) {
    for (std::size_t i = open_.size(); i-- > 0;) {
        GameWindow* window = open_[i].window.get();
        if (window->modal() || !window->on_right_panel() ||
            !std::ranges::any_of(window->hit_tables(), [&](const ui::HitTable& t) { return table_reports(t, code); })) {
            continue;
        }
        if (paused(ctx, [&] { return window->on_event(ctx, code); }) == Step::close) {
            if (const std::size_t at = index_of(window); at < open_.size()) {
                close_at(ctx, at);
            }
        }
        return true;
    }
    return false;
}

bool WindowManager::offer(WindowContext& ctx, std::uint16_t code) {
    for (std::size_t i = open_.size(); i-- > 0;) {
        GameWindow* window = open_[i].window.get();
        if (window->modal()) {
            continue;
        }
        bool reports = false;
        for (const ui::HitTable& t : window->hit_tables()) {
            reports = reports || table_reports(t, code);
        }
        if (!reports) {
            continue;
        }
        if (paused(ctx, [&] { return window->on_event(ctx, code); }) == Step::close) {
            if (const std::size_t at = index_of(window); at < open_.size()) {
                close_at(ctx, at);
            }
        }
        return true;
    }
    return false;
}

void WindowManager::day(WindowContext& ctx) {
    for (std::size_t i = 0; i < open_.size(); ++i) {
        paused(ctx, [&] { open_[i].window->on_day(ctx); });
    }
}

void WindowManager::hour(WindowContext& ctx) {
    for (std::size_t i = 0; i < open_.size(); ++i) {
        paused(ctx, [&] { open_[i].window->on_hour(ctx); });
    }
}

void WindowManager::map_redrawn(WindowContext& ctx) {
    for (std::size_t i = 0; i < open_.size(); ++i) {
        if (!open_[i].window->modal()) {
            paused(ctx, [&] { open_[i].window->on_map_redrawn(ctx); });
        }
    }
}

void WindowManager::map_part_redrawn(WindowContext& ctx, render::Rect part) {
    for (std::size_t i = 0; i < open_.size(); ++i) {
        if (!open_[i].window->modal()) {
            paused(ctx, [&] { open_[i].window->on_map_part_redrawn(ctx, part); });
        }
    }
}

void WindowManager::screen_redrawn(WindowContext& ctx) {
    for (std::size_t i = 0; i < open_.size(); ++i) {
        paused(ctx, [&] { open_[i].window->on_screen_redraw(ctx); });
    }
}

void WindowManager::layout_changed(WindowContext& ctx) {
    for (std::size_t i = 0; i < open_.size(); ++i) {
        paused(ctx, [&] { open_[i].window->on_layout_changed(ctx); });
    }
}

void WindowManager::panel_redrawn(WindowContext& ctx, int window) {
    for (std::size_t i = 0; i < open_.size(); ++i) {
        paused(ctx, [&] { open_[i].window->on_panel_redraw(ctx, window); });
    }
}

void WindowManager::pick_view_changed(WindowContext& ctx) {
    for (std::size_t i = 0; i < open_.size(); ++i) {
        paused(ctx, [&] { open_[i].window->on_pick_view_changed(ctx); });
    }
}

std::int32_t WindowManager::map_view_cut() const noexcept {
    std::int32_t cut = 0;
    for (const Open& o : open_) {
        cut = std::max(cut, o.window->map_view_cut());
    }
    return cut;
}

std::vector<render::Rect> WindowManager::rects() const {
    std::vector<render::Rect> out;
    for (const Open& o : open_) {
        const std::vector<render::Rect> r = o.window->drawn_rects();
        out.insert(out.end(), r.begin(), r.end());
    }
    return out;
}

bool WindowManager::contains(std::string_view name) const noexcept {
    for (const Open& o : open_) {
        if (o.entry->name == name) {
            return true;
        }
    }
    return false;
}

bool WindowManager::close(WindowContext& ctx, std::string_view name) {
    for (std::size_t i = 0; i < open_.size(); ++i) {
        if (open_[i].entry->name == name) {
            close_at(ctx, i);
            return true;
        }
    }
    return false;
}

bool WindowManager::close_one(WindowContext& ctx, std::string_view name) {
    for (std::size_t i = 0; i < open_.size(); ++i) {
        if (open_[i].entry->name != name) {
            continue;
        }
        Open gone = std::move(open_[i]);
        open_.erase(open_.begin() + static_cast<std::ptrdiff_t>(i));
        gone.window->close(ctx);
        if (gone.window->shrinks_map_view()) {
            ctx.view_bounds_changed();
        }
        OA4_LOG_INFO("app", "window '{}' closed alone ({} open)", gone.entry->name, open_.size());
        ctx.redraw_map();
        return true;
    }
    return false;
}

void WindowManager::close_top(WindowContext& ctx) {
    if (!open_.empty()) {
        close_at(ctx, open_.size() - 1);
    }
}

void WindowManager::close_all(WindowContext& ctx) {
    if (!open_.empty()) {
        close_at(ctx, 0);
    }
}

void WindowManager::close_at(WindowContext& ctx, std::size_t index) {
    // Windows above `index` close first: the original closes in reverse order of opening (ui.md 2.5).
    while (open_.size() > index) {
        Open top = std::move(open_.back());
        open_.pop_back();
        paused(ctx, [&] { top.window->close(ctx); });
        if (top.window->shrinks_map_view()) {
            ctx.view_bounds_changed();
        }
        OA4_LOG_INFO("app", "window '{}' closed ({} open)", top.entry->name, open_.size());
        if (open_.size() == index && !open_.empty() &&
            paused(ctx, [&] { return open_.back().window->on_resume(ctx); }) == Step::close) {
            index = open_.size() - 1;  // the window below closes with it
        }
    }
    ctx.redraw_map();
}

}  // namespace oa4::app
