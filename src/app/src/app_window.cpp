#include "oa4/app/app_window.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <utility>

#include "oa4/app/texts.hpp"
#include "oa4/core/log.hpp"
#include "oa4/ui/fmt_window.hpp"

namespace oa4::app {

namespace col = ui::colour;

void draw_window_frame(ui::Canvas& c, const ui::FmtFonts& fonts, render::Rect r, std::string_view caption) {
    const std::int32_t x2 = r.x + r.w - 1;
    const std::int32_t y2 = r.y + r.h - 1;
    c.box(r.x + 1, r.y + 1, x2 - 1, y2 - 1, col::light_grey);
    c.outline(r.x, r.y, x2, y2, col::black);
    for (const auto& [px, py] : std::array<std::pair<std::int32_t, std::int32_t>, 4>{
             {{r.x + 1, r.y + 1}, {x2 - 1, r.y + 1}, {r.x + 1, y2 - 1}, {x2 - 1, y2 - 1}}}) {
        c.pixel(px, py, col::dark);
    }
    // Title bar like `D,008,009,w-16,013` and the caption like `6,024,012,...` (ASC08L).
    c.box(r.x + 9, r.y + 10, x2 - 9, r.y + 20, col::white);
    c.outline(r.x + 8, r.y + 9, x2 - 8, r.y + 21, col::grey);
    if (fonts.asc08l != nullptr) {
        ui::draw_text8(c, *fonts.asc08l, to_small_text(caption), r.x + 24, r.y + 12, col::black);
    }
}

void draw_button(ui::Canvas& c, const ui::FmtFonts& fonts, render::Rect r, std::string_view label) {
    c.box(r.x + 1, r.y + 1, r.x + r.w - 2, r.y + r.h - 2, col::grey);
    c.outline(r.x, r.y, r.x + r.w - 1, r.y + r.h - 1, col::grey);
    if (fonts.asc16l != nullptr) {
        const std::int32_t offset = ui::FmtRenderer::centred_text_offset(r.w, label.size());
        ui::draw_text16(c, *fonts.asc16l, label, r.x + offset + 1, r.y + 1 + 3, col::black);
    }
}

void draw_arrow_button(ui::Canvas& c, render::Rect r, ButtonArrow arrow) {
    c.box(r.x + 1, r.y + 1, r.x + r.w - 2, r.y + r.h - 2, col::grey);
    c.outline(r.x, r.y, r.x + r.w - 1, r.y + r.h - 1, col::grey);
    // Triangle 11 wide and 6 high, centred; the tip row is one pixel.
    constexpr std::int32_t kRows = 6;
    const std::int32_t cx = r.x + r.w / 2;
    const std::int32_t top = r.y + (r.h - kRows) / 2;
    for (std::int32_t i = 0; i < kRows; ++i) {
        const std::int32_t half = arrow == ButtonArrow::up ? i : kRows - 1 - i;
        c.box(cx - half, top + i, cx + half, top + i, col::black);
    }
}

void draw_value_box(ui::Canvas& c, render::Rect r) {
    c.box(r.x + 1, r.y + 1, r.x + r.w - 2, r.y + r.h - 2, col::white);
    c.outline(r.x, r.y, r.x + r.w - 1, r.y + r.h - 1, col::grey);
}

void draw_label(ui::Canvas& c, const ui::FmtFonts& fonts, render::Point at, std::string_view text) {
    if (fonts.asc16l != nullptr) {
        ui::draw_text16(c, *fonts.asc16l, text, at.x, at.y, col::black);
    }
}

void draw_label_right(ui::Canvas& c, const ui::FmtFonts& fonts, std::int32_t right, std::int32_t y,
                      std::string_view text) {
    draw_label(c, fonts, {right - 8 * static_cast<std::int32_t>(text.size()), y}, text);
}

int slider_value(std::int32_t mouse_x, std::int32_t track_left, std::int32_t width, int max, int step) noexcept {
    if (width <= 0 || max <= 0 || step <= 0) {
        return 0;
    }
    const std::int64_t dx = std::clamp<std::int64_t>(mouse_x - track_left, 0, width);
    const std::int64_t raw = (dx * max + width / 2) / width;  // nearest
    const std::int64_t stepped = (raw + step / 2) / step * step;
    return static_cast<int>(std::min<std::int64_t>(stepped, max));
}

void WindowHost::update_slider(ui::Desktop& desktop) {
    const WindowSlider& s = *window_->slider;
    ui::InputRouter& in = desktop.input();
    const render::Point p = in.position();
    const render::Rect track{window_->rect.x + s.track.x, window_->rect.y + s.track.y, s.track.w, s.track.h};
    const bool inside = p.x >= track.x && p.x < track.x + track.w && p.y >= track.y && p.y < track.y + track.h;
    if (in.left_pressed_pending() && inside) {
        dragging_ = true;  // a click jumps to the position, holding drags from there
    }
    if (!dragging_) {
        return;
    }
    const int value = slider_value(p.x, track.x, track.w, s.max, s.step);
    OA4_LOG_TRACE("app", "window '{}': slider {} at x={}", window_->name, value, p.x);
    const WindowAction action = s.on_change ? s.on_change(value) : WindowAction::keep;
    if (!in.left_down()) {
        dragging_ = false;
    }
    if (action == WindowAction::redraw && window_) {
        draw(desktop);
    }
}

void WindowHost::draw(ui::Desktop& desktop) {
    const ModalWindow& w = *window_;
    const ui::CursorPause pause(desktop);
    desktop.hover().clear(desktop.canvas());
    ui::Canvas& c = desktop.canvas();
    const ui::FmtFonts& fonts = desktop.resources().fonts;
    if (w.draw_all) {
        hits_ = w.draw_all({w.rect.x, w.rect.y});
        return;
    }
    if (w.layout) {
        const ui::FmtRenderer renderer(*w.layout, fonts);
        hits_ = renderer.draw(c, 0, w.rect.x, w.rect.y, desktop.window_defaults).hits;
        if (w.paint) {
            w.paint(c, fonts, {w.rect.x, w.rect.y});
        }
        return;
    }
    draw_window_frame(c, fonts, w.rect, w.caption);
    hits_.clear();
    for (const WindowButton& b : w.buttons) {
        const render::Rect abs{w.rect.x + b.rect.x, w.rect.y + b.rect.y, b.rect.w, b.rect.h};
        if (b.arrow != ButtonArrow::none) {
            draw_arrow_button(c, abs, b.arrow);
        } else {
            draw_button(c, fonts, abs, b.label);
        }
        hits_.push_back(ui::make_box(ui::kHitOffset, b.id, b.rect.x, b.rect.y, b.rect.x + b.rect.w - 1,
                                     b.rect.y + b.rect.h - 1, ui::kFlagHoverGrey));
    }
    hits_.push_back(ui::HitEntry{});
    if (w.paint) {
        w.paint(c, fonts, {w.rect.x, w.rect.y});
    }
}

void WindowHost::open(ui::Desktop& desktop, ModalWindow window) {
    OA4_LOG_SCOPE("WindowHost::open", "name={} at={},{} size={}x{}", window.name, window.rect.x, window.rect.y,
                  window.rect.w, window.rect.h);
    if (window_) {
        close(desktop);
    }
    {
        const ui::CursorPause pause(desktop);
        desktop.hover().clear(desktop.canvas());
        desktop.stack().save(desktop.canvas(), window.save_id, window.rect.x, window.rect.y, window.rect.w,
                             window.rect.h);
    }
    window_ = std::move(window);
    dragging_ = false;
    hover_id_ = -1;
    draw(desktop);
    OA4_LOG_DEBUG("app", "window '{}' opened", window_->name);
}

void WindowHost::redraw(ui::Desktop& desktop) {
    if (window_) {
        draw(desktop);
    }
}

void WindowHost::close(ui::Desktop& desktop) {
    if (!window_) {
        return;
    }
    {
        const ui::CursorPause pause(desktop);
        desktop.hover().clear(desktop.canvas());
        desktop.stack().restore(desktop.canvas(), window_->save_id, window_->rect.x, window_->rect.y);
    }
    OA4_LOG_DEBUG("app", "window '{}' closed", window_->name);
    auto on_closed = std::move(window_->on_closed);
    window_.reset();
    if (on_closed) {
        on_closed();
    }
}

bool WindowHost::update(ui::Desktop& desktop) {
    if (!window_) {
        return false;
    }
    if (window_->any_event_closes) {
        const render::Size s = desktop.canvas().framebuffer().size();
        const ui::HitTable all{ui::make_box(ui::kHitAbsolute, 32, 0, 0, s.w - 1, s.h - 1), ui::HitEntry{}};
        const std::array<const ui::HitTable*, 1> tables{&all};
        if (desktop.poll({.tables = tables}).code != 0) {
            close(desktop);
        }
        return window_.has_value();
    }
    if (window_->slider) {
        update_slider(desktop);
    }
    if (window_->on_poll) {
        apply(desktop, window_->on_poll(desktop));
        if (!window_) {
            return false;
        }
    }
    const std::array<const ui::HitTable*, 1> tables{&hits_};
    const ui::PollResult r = desktop.poll({.dx = window_->rect.x, .dy = window_->rect.y, .tables = tables});
    if (const std::int32_t id = r.hover ? r.hover->id : 0; window_->on_hover && id != hover_id_) {
        hover_id_ = id;
        apply(desktop, window_->on_hover(id));
        if (!window_) {
            return false;
        }
    }
    if (r.enter && window_->on_enter && window_->on_enter()) {
        if (window_) {
            draw(desktop);
        }
        return window_.has_value();
    }
    if (r.code == 0) {
        return true;
    }
    if (r.code == ui::event::escape) {
        if (window_->on_escape && window_->on_escape()) {
            if (window_) {
                draw(desktop);
            }
            return window_.has_value();
        }
        close(desktop);
        return false;
    }
    if (r.code < 1000) {
        if (window_->on_key && r.code != 0) {
            const WindowAction action = window_->on_key(r.code);
            if (!window_) {
                return false;
            }
            if (action == WindowAction::close) {
                close(desktop);
            } else if (action == WindowAction::redraw) {
                draw(desktop);
            }
        }
        return window_.has_value();  // other keys and shortcuts do nothing in a window
    }
    OA4_LOG_DEBUG("app", "window '{}': button {}", window_->name, r.code);
    const WindowAction action = window_->on_click ? window_->on_click(r.code) : WindowAction::close;
    if (!window_) {
        return false;  // the handler closed it (e.g. opened another window)
    }
    if (action == WindowAction::close) {
        close(desktop);
    } else if (action == WindowAction::redraw) {
        draw(desktop);
    }
    return window_.has_value();
}

void WindowHost::apply(ui::Desktop& desktop, WindowAction action) {
    if (!window_) {
        return;
    }
    if (action == WindowAction::close) {
        close(desktop);
    } else if (action == WindowAction::redraw) {
        draw(desktop);
    }
}

bool WindowHost::wheel(ui::Desktop& desktop, int notches, render::Point at) {
    if (!window_ || notches == 0 || window_->any_event_closes) {
        return false;
    }
    if (window_->on_wheel) {
        apply(desktop, window_->on_wheel(notches, {at.x - window_->rect.x, at.y - window_->rect.y}));
        return true;
    }
    // A list's arrows sit at its right edge: the list under the mouse is the one whose arrow is the nearest to the
    // right of the mouse (else the rightmost).
    const ButtonArrow want = notches > 0 ? ButtonArrow::up : ButtonArrow::down;
    const std::int32_t mouse_x = at.x - window_->rect.x;
    const WindowButton* best = nullptr;
    const auto key = [&](const WindowButton& b) {
        const std::int32_t cx = b.rect.x + b.rect.w / 2;
        return cx >= mouse_x ? cx - mouse_x : 100000 + (mouse_x - cx);
    };
    for (const WindowButton& b : window_->buttons) {
        if (b.arrow == want && b.scrolls && (best == nullptr || key(b) < key(*best))) {
            best = &b;
        }
    }
    if (best == nullptr || !window_->on_click) {
        return false;
    }
    const std::int32_t id = best->id;
    for (int i = 0; i < std::abs(notches) && window_; ++i) {
        OA4_LOG_DEBUG("app", "window '{}': wheel -> button {}", window_->name, id);
        apply(desktop, window_->on_click(id));
    }
    return true;
}

}  // namespace oa4::app
