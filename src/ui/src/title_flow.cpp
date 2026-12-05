#include "oa4/ui/title_flow.hpp"

#include <array>
#include <span>
#include <string_view>

#include "oa4/core/log.hpp"

namespace oa4::ui {

void draw_list_rows(Desktop& desktop, const DrawnWindow& window, render::Point at, std::span<const std::string> rows) {
    const CursorPause pause(desktop);
    desktop.hover().clear(desktop.canvas());
    const formats::BitmapFont* font = desktop.resources().fonts.asc16l;
    for (std::size_t i = 0; i < system_menu::list_rows; ++i) {
        const auto id = static_cast<std::int32_t>(system_menu::list_first_row + i);
        const HitEntry* box = nullptr;
        for (const HitEntry& e : window.hits) {
            if (e.kind == kHitOffset && e.id == id) {
                box = &e;
                break;
            }
        }
        if (box == nullptr) {
            OA4_LOG_DEBUG("ui", "list window {} has no row box {}", window.id, id);
            continue;
        }
        // Boxes are window relative (origin = window position).
        const std::int32_t x1 = at.x + box->x1;
        const std::int32_t y1 = at.y + box->y1;
        desktop.canvas().box(x1, y1, at.x + box->x2, at.y + box->y2, colour::grey);
        if (font != nullptr && i < rows.size()) {
            draw_text16(desktop.canvas(), *font, rows[i], x1 + 1, y1 + 3, colour::black);
        }
    }
}

void TitleFlow::start(Desktop& desktop) {
    OA4_LOG_SCOPE("TitleFlow::start", "has_game={}", has_game);
    {
        const CursorPause pause(desktop);
        desktop.draw_picture("OVER05.256", 0, 0);
    }
    desktop.input().set_position({420, 20});
    desktop.cursor().move(desktop.canvas().framebuffer(), {420, 20});
    desktop.show_cursor();
    open_menu(desktop);
}

const formats::IndexedImage* TitleFlow::menu_picture(Desktop& desktop) {
    PictureSource* pictures = desktop.resources().pictures;
    const formats::IndexedImage* base = pictures != nullptr ? pictures->picture("MENUSYS2.256") : nullptr;
    if (base == nullptr || extras.empty()) {
        return base;
    }
    if (composed_from_ != base || composed_for_ != extras) {
        MenuLetters letters(*base, german_picture ? german_menu_labels() : std::span<const std::string_view>{});
        letters.set_fallback(desktop.resources().fonts.asc16s);
        composed_ = compose_system_menu(*base, extras, letters, desktop.resources().fonts.asc16s);
        composed_from_ = base;
        composed_for_ = extras;
    }
    return &composed_;
}

render::Point TitleFlow::subwindow_position(std::uint16_t id) const {
    const std::int32_t slot = system_menu_slot(id, menu_open_ ? menu_extras_ : extras);
    const std::int32_t x = menu_open_ ? open_menu_x_ : menu_x;
    return slot < 0 ? system_menu_subwindow_position(id, x) : system_menu_slot_position(slot, x);
}

void TitleFlow::open_menu(Desktop& desktop) {
    OA4_LOG_DEBUG("ui", "System menu opened (game {}, {} remake items)", has_game, extras.size());
    if (const formats::IndexedImage* picture = menu_picture(desktop)) {
        desktop.draw_image(*picture, menu_x, system_menu::y, system_menu::background_id);
    } else {
        OA4_LOG_ERROR("ui", "picture MENUSYS2.256 is not available (System menu)");
    }
    open_menu_x_ = menu_x;
    menu_extras_ = extras;
    menu_table_ = system_menu_table(has_game, menu_extras_);
    menu_open_ = true;
    state_ = State::menu;
}

void TitleFlow::close_menu(Desktop& desktop) {
    {
        const CursorPause pause(desktop);
        desktop.hover().clear(desktop.canvas());
        desktop.stack().restore(desktop.canvas(), system_menu::background_id, open_menu_x_, system_menu::y);
    }
    menu_open_ = false;
    state_ = State::closed;
}

void TitleFlow::close_list(Desktop& desktop) {
    desktop.close_window(list_window_id_, list_pos_.x, list_pos_.y);
    list_item_ = 0;
}

void TitleFlow::close(Desktop& desktop) {
    OA4_LOG_DEBUG("ui", "title flow closed (state {})", static_cast<int>(state_));
    // Reverse order of opening: message, list window, menu.
    if (state_ == State::message) {
        message_.close(desktop);
    }
    if (list_item_ != 0) {
        close_list(desktop);
    }
    if (menu_open_) {
        close_menu(desktop);
    }
    state_ = State::closed;
}

void TitleFlow::open_list_window(Desktop& desktop, std::uint16_t id) {
    list_window_id_ = id == system_menu::new_game ? 0U : 1U;
    list_item_ = id;
    list_pos_ = subwindow_position(id);
    list_ = desktop.open_window(list_window_id_, list_pos_.x, list_pos_.y);
    state_ = State::list_window;
    refresh_list(desktop);
}

void TitleFlow::refresh_list(Desktop& desktop) {
    if (state_ != State::list_window || !list_rows) {
        return;
    }
    const std::vector<std::string> rows = list_rows(list_item_);
    draw_list_rows(desktop, list_, list_pos_, rows);
}

void TitleFlow::show_message(Desktop& desktop, const ResolvedMessage& message) {
    if (state_ != State::message) {
        resume_ = state_ == State::release_wait ? resume_ : state_;
    }
    message_.open(desktop, message, &voice);
    state_ = State::message;
}

void TitleFlow::update(Desktop& desktop) {
    switch (state_) {
        case State::closed:
            return;
        case State::message:
            if (message_.update(desktop)) {
                state_ = State::release_wait;
            }
            return;
        case State::release_wait: {
            const PollResult r = desktop.poll({});
            if (r.code == 0 && !desktop.input().button_down()) {
                state_ = resume_;
            }
            return;
        }
        case State::list_window: {
            const std::array<const HitTable*, 1> tables{&list_.hits};
            const PollResult r = desktop.poll({.dx = list_pos_.x, .dy = list_pos_.y, .tables = tables});
            if (r.code == event::escape) {
                close_list(desktop);
                state_ = State::menu;
            } else if (r.code != 0 && on_item) {
                on_item(*this, desktop, r.code);
            }
            return;
        }
        case State::menu:
            break;
    }
    const std::array<const HitTable*, 1> tables{&menu_table_};
    const PollResult r = desktop.poll({.dx = open_menu_x_, .dy = system_menu::y, .tables = tables});
    switch (r.code) {
        case 0:
            return;
        case system_menu::new_game:
        case system_menu::load_game:
        case system_menu::save_game:
            open_list_window(desktop, r.code);
            return;
        case system_menu::quit:
            if (on_quit) {
                on_quit(*this, desktop);
            } else {
                quit_ = true;
            }
            return;
        case event::escape:
        case event::system:
            if (has_game) {
                close_menu(desktop);
                if (on_menu_closed) {
                    on_menu_closed();
                }
            }
            return;
        default:
            if (on_item) {
                on_item(*this, desktop, r.code);
            }
            return;
    }
}

}  // namespace oa4::ui
