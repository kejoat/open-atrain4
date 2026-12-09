#pragma once
// Runs the open GameWindows (game_window.hpp): a stack in opening order, modal windows on top get the events, closing
// goes in reverse order. Non-blocking like the rest of the app: update() is one poll per call.
#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

#include "oa4/app/windows/game_window.hpp"
#include "oa4/app/windows/registry.hpp"

namespace oa4::app {

class WindowManager {
public:
    // Opening a non-modal window that is already open retriggers it instead (GameWindow::retrigger).
    // Issues the entry's opening command, creates the window and opens it on top. Returns false when
    // it closed at once (stub, legacy hand-over, refused).
    bool open(WindowContext& ctx, const WindowEntry& entry);
    // One poll of the topmost modal window: Esc / right click close it, other events go to on_event.
    void update(WindowContext& ctx);
    // The mouse wheel over the topmost modal window (GameWindow::on_wheel). False when no modal window is open.
    bool wheel(WindowContext& ctx, int notches, render::Point at);
    // Alt + wheel (#210): the topmost modal window steps the view level; nullopt when none is open or it has none.
    std::optional<int> level_wheel(WindowContext& ctx, int dir);
    // Shift + wheel (#400): the topmost modal window steps its build height; nullopt when none is open or it has none.
    std::optional<int> build_height(WindowContext& ctx, int dir);
    [[nodiscard]] bool modal_open() const noexcept;
    [[nodiscard]] bool empty() const noexcept { return open_.empty(); }
    [[nodiscard]] std::size_t size() const noexcept { return open_.size(); }
    // Name of the topmost window, empty when none is open.
    [[nodiscard]] std::string_view top_name() const noexcept {
        return open_.empty() ? std::string_view{} : open_.back().entry->name;
    }
    // Names in opening order (tests, logs).
    [[nodiscard]] std::vector<std::string_view> names() const;

    // Non-modal windows: their hit tables, polled with the map screen's (offset 0) ...
    void collect_tables(std::vector<const ui::HitTable*>& out) const;
    // The tables of the open left sub-menus (non-modal windows opened by the left panel, #114).
    void collect_menu_tables(std::vector<const ui::HitTable*>& out) const;
    // The tables of the non-modal windows on the right panel (the vehicle numbers), polled by a map tool (#245).
    void collect_panel_tables(std::vector<const ui::HitTable*>& out) const;
    // True when such a window's table reports `code`; offer_panel hands it the event.
    [[nodiscard]] bool panel_reports(std::uint16_t code) const;
    bool offer_panel(WindowContext& ctx, std::uint16_t code);
    // ... and a code of that poll: true when a non-modal window's table reports it (then it got the event).
    bool offer(WindowContext& ctx, std::uint16_t code);
    // Refresh of every open window.
    void day(WindowContext& ctx);
    void hour(WindowContext& ctx);
    // The map view was redrawn: non-modal windows lying over it draw themselves again.
    void map_redrawn(WindowContext& ctx);
    // Only `part` of the map view was redrawn (GameWindow::on_map_part_redrawn of the non-modal windows).
    void map_part_redrawn(WindowContext& ctx, render::Rect part);
    // The map screen was drawn as a whole: every open window may draw itself again (GameWindow::on_screen_redraw).
    void screen_redrawn(WindowContext& ctx);
    // The map windows' layout changed (GameWindow::on_layout_changed).
    void layout_changed(WindowContext& ctx);
    // The right panel of map window `window` was drawn again (GameWindow::on_panel_redraw).
    void panel_redrawn(WindowContext& ctx, int window);
    // The view the mouse picks in changed (GameWindow::on_pick_view_changed, #187).
    void pick_view_changed(WindowContext& ctx);
    // The topmost window is a map tool that follows the picked view (GameWindow::follows_pick_view).
    [[nodiscard]] bool top_follows_pick_view() const noexcept {
        return !open_.empty() && open_.back().window->follows_pick_view();
    }
    // Rows the open windows take off the bottom of the map view (the largest GameWindow::map_view_cut).
    [[nodiscard]] std::int32_t map_view_cut() const noexcept;
    [[nodiscard]] bool contains(std::string_view name) const noexcept;
    // The topmost window is a map tool that lets the right panel's buttons through (#245).
    [[nodiscard]] bool top_passes_panel_events() const noexcept {
        return !open_.empty() && open_.back().window->passes_panel_events();
    }
    // The rectangles of every open window (GameWindow::drawn_rects), for placing things clear of them (#355).
    [[nodiscard]] std::vector<render::Rect> rects() const;

    // Closes the window `name` (and the windows above it); false when it is not open.
    bool close(WindowContext& ctx, std::string_view name);
    // Closes only the window `name`; the windows above it stay open. For non-modal panels that do not overlap the
    // windows above them (the left sub-menus under Optionen, ui.md 9). False when it is not open.
    bool close_one(WindowContext& ctx, std::string_view name);
    // Closes the topmost window / all windows in reverse order.
    void close_top(WindowContext& ctx);
    void close_all(WindowContext& ctx);
    // Forgets every window without drawing (the canvas was rebuilt, its saved backgrounds are gone).
    void drop() noexcept { open_.clear(); }

private:
    struct Open {
        const WindowEntry* entry = nullptr;
        std::unique_ptr<GameWindow> window;
        // Opened while the left button was down: the click that opened it is not this window's (no events, no
        // on_poll) until the button is released or pressed again.
        bool wait_release = false;
        // A right-panel event of a map tool ran for the press that is still down (#245).
        bool panel_down = false;
    };
    void close_at(WindowContext& ctx, std::size_t index);
    [[nodiscard]] std::size_t index_of(const GameWindow* window) const noexcept;

    std::vector<Open> open_;
};

// True when a poll of `table` can report `code` (box ids and grid cell ids; ui.md 2.4).
[[nodiscard]] bool table_reports(const ui::HitTable& table, std::uint16_t code) noexcept;

}  // namespace oa4::app
