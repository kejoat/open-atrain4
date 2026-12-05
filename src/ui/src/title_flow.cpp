#include "oa4/ui/title_flow.hpp"

#include <array>

#include "oa4/core/log.hpp"

namespace oa4::ui {

namespace {
// Remake Extras item below the menu picture: a 144 x 22 strip with one item box in the menu's 20-pixel rhythm.
constexpr std::int32_t kExtrasStripH = 22;
constexpr std::int32_t kExtrasItemY1 = system_menu::height + 1;
constexpr std::int32_t kExtrasItemY2 = kExtrasItemY1 + 17;
}  // namespace

HitTable system_menu_table(bool has_game, bool extras) {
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
    if (extras) {
        t.push_back(make_box(kHitOffset, system_menu::extras, 8, kExtrasItemY1, 135, kExtrasItemY2, kFlagHoverGrey));
    }
    t.push_back(HitEntry{});
    return t;
}

render::Point system_menu_subwindow_position(std::uint16_t id, std::int32_t menu_x, std::int32_t menu_y) {
    return {((menu_x - 1) / 16) * 16, ((static_cast<std::int32_t>(id) * 20 + menu_y - 3156) / 16) * 16};
}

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

void TitleFlow::draw_extras_item(Desktop& desktop) {
    const CursorPause pause(desktop);
    Canvas& c = desktop.canvas();
    const std::int32_t x = system_menu::x;
    const std::int32_t y = system_menu::y + system_menu::height;
    desktop.stack().save(c, system_menu::extras_background_id, x, y, 144, kExtrasStripH);
    c.box(x, y, x + 143, y + kExtrasStripH - 1, colour::light_grey);
    c.outline(x, y, x + 143, y + kExtrasStripH - 1, colour::black);
    c.box(x + 8, system_menu::y + kExtrasItemY1, x + 135, system_menu::y + kExtrasItemY2, colour::grey);
    if (const formats::BitmapFont* font = desktop.resources().fonts.asc16l) {
        const std::int32_t offset = FmtRenderer::centred_text_offset(128, extras_label.size());
        draw_text16(c, *font, extras_label, x + 8 + offset + 1, system_menu::y + kExtrasItemY1 + 1, colour::black);
    }
    extras_open_ = true;
}

void TitleFlow::open_menu(Desktop& desktop) {
    OA4_LOG_DEBUG("ui", "System menu opened (game {}, extras '{}')", has_game, extras_label);
    desktop.draw_picture("MENUSYS2.256", system_menu::x, system_menu::y, system_menu::background_id);
    if (!extras_label.empty()) {
        draw_extras_item(desktop);
    }
    menu_table_ = system_menu_table(has_game, !extras_label.empty());
    menu_open_ = true;
    state_ = State::menu;
}

void TitleFlow::close_menu(Desktop& desktop) {
    {
        const CursorPause pause(desktop);
        desktop.hover().clear(desktop.canvas());
        if (extras_open_) {
            desktop.stack().restore(desktop.canvas(), system_menu::extras_background_id, system_menu::x,
                                    system_menu::y + system_menu::height);
            extras_open_ = false;
        }
        desktop.stack().restore(desktop.canvas(), system_menu::background_id, system_menu::x, system_menu::y);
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
    list_pos_ = system_menu_subwindow_position(id);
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
    const PollResult r = desktop.poll({.dx = system_menu::x, .dy = system_menu::y, .tables = tables});
    switch (r.code) {
        case 0:
            return;
        case system_menu::new_game:
        case system_menu::load_game:
        case system_menu::save_game:
            open_list_window(desktop, r.code);
            return;
        case system_menu::quit:
            quit_ = true;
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
