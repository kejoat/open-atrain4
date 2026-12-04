#include "oa4/ui/title_flow.hpp"

#include <array>

#include "oa4/core/log.hpp"

namespace oa4::ui {

HitTable system_menu_table(bool has_game) {
    HitTable t;
    if (has_game) {
        t.push_back(make_box(kHitOffset, 0x88, 8, 172, 135, 191, kFlagHoverGrey));
    }
    for (std::int32_t i = 0; i < 8; ++i) {
        const auto id = static_cast<std::int32_t>(system_menu::new_game) + i;
        const bool always = id == system_menu::new_game || id == system_menu::load_game || id == system_menu::options ||
                            id == system_menu::speed || id == system_menu::quit;
        if (always || has_game) {
            t.push_back(make_box(kHitOffset, id, 8, 13 + 20 * i, 135, 13 + 20 * i + 17, kFlagHoverGrey));
        }
    }
    t.push_back(HitEntry{});
    return t;
}

render::Point system_menu_subwindow_position(std::uint16_t id, std::int32_t menu_x, std::int32_t menu_y) {
    return {((menu_x - 1) / 16) * 16, ((static_cast<std::int32_t>(id) * 20 + menu_y - 3156) / 16) * 16};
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

void TitleFlow::open_menu(Desktop& desktop) {
    desktop.draw_picture("MENUSYS2.256", system_menu::x, system_menu::y, system_menu::background_id);
    menu_table_ = system_menu_table(has_game);
    menu_open_ = true;
    state_ = State::menu;
}

void TitleFlow::close_menu(Desktop& desktop) {
    const CursorPause pause(desktop);
    desktop.hover().clear(desktop.canvas());
    desktop.stack().restore(desktop.canvas(), system_menu::background_id, system_menu::x, system_menu::y);
    menu_open_ = false;
    state_ = State::closed;
    if (on_menu_closed) {
        on_menu_closed();
    }
}

void TitleFlow::open_list_window(Desktop& desktop, std::uint16_t id) {
    list_window_id_ = id == system_menu::new_game ? 0U : 1U;
    list_pos_ = system_menu_subwindow_position(id);
    list_ = desktop.open_window(list_window_id_, list_pos_.x, list_pos_.y);
    state_ = State::list_window;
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
                desktop.close_window(list_window_id_, list_pos_.x, list_pos_.y);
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
    const PollResult r = desktop.poll({.dx = system_menu::x, .dy = system_menu::y, .tables = tables});
    switch (r.code) {
        case 0:
            return;
        case system_menu::new_game:
        case system_menu::load_game:
            open_list_window(desktop, r.code);
            return;
        case system_menu::quit:
            quit_ = true;
            return;
        case event::escape:
        case event::system:
            if (has_game) {
                close_menu(desktop);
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
