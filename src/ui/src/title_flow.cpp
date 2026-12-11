#include "oa4/ui/title_flow.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <iterator>
#include <span>
#include <string_view>
#include <tuple>

#include "oa4/core/log.hpp"

namespace oa4::ui {

namespace {
constexpr std::int32_t kGlyphW = 8;
constexpr std::int32_t kThumbIndent = 31;  // the thumbnail (x+4, 24 wide) plus a small gap (#372)
constexpr std::int32_t kRightPad = 4;

// Name (clipped with "..") | date, left to right, value right-aligned: everything stays inside the row box.
void draw_modern_row(Desktop& desktop, const formats::BitmapFont& font, std::string_view row, std::int32_t x1,
                     std::int32_t x2, std::int32_t y1) {
    std::array<std::string_view, 3> f{};
    std::size_t start = 0;
    for (std::size_t k = 0; k < f.size() && start <= row.size(); ++k) {
        const std::size_t end = std::min(row.find(kModernRowSep, start), row.size());
        f[k] = row.substr(start, end - start);
        start = end + 1;
    }
    const auto width = [](std::string_view s) { return kGlyphW * static_cast<std::int32_t>(s.size()); };
    std::int32_t right = x2 - kRightPad;
    if (!f[2].empty()) {
        right -= width(f[2]);
        draw_text16(desktop.canvas(), font, f[2], right, y1 + 3, colour::black);
        right -= kGlyphW;
    }
    if (!f[1].empty()) {
        right -= width(f[1]);
        draw_text16(desktop.canvas(), font, f[1], right, y1 + 3, colour::black);
        right -= kGlyphW;
    }
    const std::int32_t left = x1 + kThumbIndent;
    const auto room = std::max(0, (right - left) / kGlyphW);
    std::string name(f[0]);
    if (static_cast<std::int32_t>(name.size()) > room) {
        name = room > 2 ? name.substr(0, static_cast<std::size_t>(room - 2)) + ".."
                        : name.substr(0, static_cast<std::size_t>(room));
    }
    draw_text16(desktop.canvas(), font, name, left, y1 + 3, colour::black);
}
}  // namespace

void draw_list_rows(Desktop& desktop, const DrawnWindow& window, render::Point at, std::span<const std::string> rows,
                    std::size_t row_count) {
    const CursorPause pause(desktop);
    desktop.hover().clear(desktop.canvas());
    const formats::BitmapFont* font = desktop.resources().fonts.asc16l;
    for (std::size_t i = 0; i < row_count; ++i) {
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
        if (font == nullptr || i >= rows.size()) {
            continue;
        }
        const std::string_view row = rows[i];
        if (row.find(kModernRowSep) != std::string_view::npos) {
            draw_modern_row(desktop, *font, row, x1, at.x + box->x2, y1);
            continue;
        }
        std::size_t start = 0;
        for (std::size_t field = 0; start <= row.size(); ++field) {
            const std::size_t end = std::min(row.find('\t', start), row.size());
            const std::string_view text = row.substr(start, end - start);
            start = end + 1;
            if (field > kSaveFieldEnds.size()) {
                OA4_LOG_DEBUG("ui", "list row {}: field {} has no place; not drawn", i, field);
                continue;
            }
            const std::int32_t right = field == 0 ? 0 : at.x + kSaveFieldEnds[field - 1];
            // Field 0 starts one glyph cell into the row box: x1 + 9 (captures title/02, 04, system/04).
            const std::int32_t x = field == 0 ? x1 + 9 : right - 8 * static_cast<std::int32_t>(text.size());
            draw_text16(desktop.canvas(), *font, text, x, y1 + 3, colour::black);
        }
    }
}

void draw_list_drive(Desktop& desktop, render::Point at, char drive) {
    const formats::BitmapFont* font = desktop.resources().fonts.asc16s;
    if (font == nullptr || drive == '\0') {
        return;
    }
    const CursorPause pause(desktop);
    const bool hovered = desktop.hover().suspend(desktop.canvas());
    desktop.canvas().glyph_inverse(*font, static_cast<std::uint8_t>(drive), at.x + 14, at.y + 29, colour::grey, 10,
                                   colour::black);
    desktop.hover().resume(desktop.canvas(), hovered);
}

ScrollThumb scroll_thumb(const render::Rect& t, std::size_t top, std::size_t visible, std::size_t count) noexcept {
    const auto shown = static_cast<std::int32_t>(std::max<std::size_t>(visible, 1));
    const auto total = std::max(static_cast<std::int32_t>(count), shown);
    const auto first = static_cast<std::int32_t>(top);
    const std::int32_t h = std::max<std::int32_t>(3, t.h * shown / total);
    const std::int32_t y0 =
        total - first <= shown ? t.y + t.h - h : std::min(t.y + (t.h * first / total), t.y + t.h - h);
    return {y0, h};
}

std::optional<std::size_t> ScrollTrackDrag::follow(const InputRouter& in, render::Point origin,
                                                   const ScrollColumn& column, std::size_t top, std::size_t visible,
                                                   std::size_t count) {
    const render::Rect t{origin.x + column.track.x, origin.y + column.track.y, column.track.w, column.track.h};
    const render::Point p = in.position();
    const bool down = in.left_down();
    const std::size_t shown = std::max<std::size_t>(visible, 1);
    if (count <= shown || t.h <= 0) {
        mode_ = Mode::none;
        return std::nullopt;
    }
    const std::size_t max_top = count - shown;
    const std::size_t page = shown > 1 ? shown - 1 : 1;
    const ScrollThumb thumb = scroll_thumb(t, top, shown, count);
    // One page toward the pointer; none when the thumb already covers it.
    const auto page_toward = [&]() -> std::optional<std::size_t> {
        if (p.y < thumb.y) {
            return top > page ? top - page : 0;
        }
        if (p.y >= thumb.y + thumb.h) {
            return std::min(top + page, max_top);
        }
        return std::nullopt;
    };
    std::optional<std::size_t> result;
    if (in.left_pressed_pending() && p.x >= t.x && p.x < t.x + t.w && p.y >= t.y && p.y < t.y + t.h) {
        held_ = 0;
        if (p.y >= thumb.y && p.y < thumb.y + thumb.h) {
            mode_ = Mode::thumb;
            grab_ = p.y - thumb.y;
        } else {
            mode_ = Mode::page;
            result = page_toward();
        }
    } else if (mode_ == Mode::thumb && down) {
        const std::int32_t range = t.h - thumb.h;
        if (range > 0) {
            const std::int64_t pos = std::clamp<std::int64_t>(p.y - grab_ - t.y, 0, range);
            result = static_cast<std::size_t>((pos * static_cast<std::int64_t>(max_top) + range / 2) / range);
        }
    } else if (mode_ == Mode::page && down) {
        ++held_;
        if (held_ >= kRepeatDelay && (held_ - kRepeatDelay) % kRepeatEvery == 0) {
            result = page_toward();
        }
    }
    if (!down) {
        mode_ = Mode::none;
    }
    if (result && *result == top) {
        result.reset();
    }
    return result;
}

namespace {
void draw_thumb(Canvas& canvas, const render::Rect& t, std::size_t top, std::size_t visible, std::size_t count,
                bool held) {
    const ScrollThumb thumb = scroll_thumb(t, top, visible, count);
    canvas.box(t.x, thumb.y, t.x + t.w - 1, thumb.y + thumb.h - 1, colour::white);
    canvas.outline(t.x, thumb.y, t.x + t.w - 1, thumb.y + thumb.h - 1, held ? colour::hover_yellow : colour::dark);
}
}  // namespace

void draw_scroll_column(Desktop& desktop, render::Point at, const ScrollColumn& column, std::size_t top,
                        std::size_t visible, std::size_t count, bool held) {
    // Colours of the original's list scroll parts (ui.md 2.3 `C` boxes, 2.9 tracks 78 / 81).
    constexpr std::uint8_t kTrackLine = colour::grey;
    constexpr std::uint8_t kTrackGround = colour::light_grey;
    const CursorPause pause(desktop);
    desktop.hover().clear(desktop.canvas());
    Canvas& canvas = desktop.canvas();
    const formats::BitmapFont* font = desktop.resources().fonts.asc16l;
    // The two `C` boxes: bevel 1, so filled and outlined in grey; the glyphs at (x - 1, y + 2) and (x - 1, y + 3).
    for (const auto& [box, glyphs, dy] : {std::tuple{column.up, "vw", 2}, std::tuple{column.down, "xy", 3}}) {
        const std::int32_t x = at.x + box.x;
        const std::int32_t y = at.y + box.y;
        canvas.box(x, y, x + box.w - 1, y + box.h - 1, colour::grey);
        if (font != nullptr) {
            draw_text16(canvas, *font, glyphs, x - 1, y + dy, colour::black);
        }
    }
    // Track: grid lines every 4 px; thumb visible / count of the track, at the bottom when the last entry is shown.
    const render::Rect t{at.x + column.track.x, at.y + column.track.y, column.track.w, column.track.h};
    for (std::int32_t y = t.y; y < t.y + t.h; ++y) {
        for (std::int32_t x = t.x; x < t.x + t.w; ++x) {
            canvas.pixel(x, y, (x - t.x) % 4 == 0 || (y - t.y) % 4 == 3 ? kTrackLine : kTrackGround);
        }
    }
    draw_thumb(canvas, t, top, visible, count, held);
}

void ScrollTrackDrag::refresh(Desktop& desktop, render::Point origin, const ScrollColumn& column, std::size_t top,
                              std::size_t visible, std::size_t count) {
    const bool held = thumb_held();
    if (held == shown_held_) {
        return;
    }
    shown_held_ = held;
    if (count <= std::max<std::size_t>(visible, 1)) {
        return;
    }
    const CursorPause pause(desktop);
    desktop.hover().clear(desktop.canvas());
    draw_thumb(desktop.canvas(), {origin.x + column.track.x, origin.y + column.track.y, column.track.w, column.track.h},
               top, visible, count, held);
}

void add_scroll_column_hits(HitTable& hits, const ScrollColumn& column, std::uint16_t up_id, std::uint16_t down_id) {
    const auto entry = [](std::uint16_t id, const render::Rect& r) {
        return make_box(kHitOffset, id, r.x, r.y, r.x + r.w - 1, r.y + r.h - 1, kFlagHoverGrey);
    };
    const auto end = !hits.empty() && hits.back().kind == kHitEnd ? hits.end() - 1 : hits.end();
    hits.insert(end, {entry(up_id, column.up), entry(down_id, column.down)});
}

void draw_list_scroll(Desktop& desktop, render::Point at, std::size_t top, std::size_t count, std::size_t rows,
                      bool held) {
    draw_scroll_column(desktop, at, list_scroll_column(rows), top, std::max(rows, system_menu::list_rows), count, held);
}

void add_list_scroll_hits(HitTable& hits, std::size_t rows) {
    add_scroll_column_hits(hits, list_scroll_column(rows), system_menu::list_up, system_menu::list_down);
}

namespace {
formats::FmtWindow grown_rows(const formats::FmtWindow& window, std::size_t rows);
}

formats::FmtWindow grown_list_window(const formats::FmtWindow& window, std::size_t rows, std::int32_t extra_width) {
    formats::FmtWindow out = grown_rows(window, rows);
    if (extra_width > 0) {
        out.width += static_cast<std::uint32_t>(extra_width);
        for (formats::FmtRecord& r : out.records) {
            if ((r.type == 'D' || r.type == 'b') && r.numbers.size() > 2) {
                r.numbers[2] += extra_width;  // the title bar and the row boxes (x, y, width, height)
            }
        }
    }
    return out;
}

namespace {
formats::FmtWindow grown_rows(const formats::FmtWindow& window, std::size_t rows) {
    formats::FmtWindow out = window;
    if (rows == system_menu::list_rows || rows == 0) {
        return out;
    }
    if (rows < system_menu::list_rows) {  // shorter: drop the last row boxes (they are the window's last `b` records)
        for (std::size_t k = rows; k < system_menu::list_rows; ++k) {
            const auto last_row = std::ranges::find_if(out.records.rbegin(), out.records.rend(),
                                                       [](const formats::FmtRecord& r) { return r.type == 'b'; });
            if (last_row == out.records.rend()) {
                OA4_LOG_WARN("ui", "list window {} has no row record to drop; drawn with its own rows", window.id);
                return window;
            }
            out.records.erase(std::next(last_row).base());
            out.height -= static_cast<std::uint32_t>(system_menu::list_row_pitch);
        }
        return out;
    }
    const auto last = std::ranges::find_if(window.records.rbegin(), window.records.rend(),
                                           [](const formats::FmtRecord& r) { return r.type == 'b'; });
    if (last == window.records.rend() || last->numbers.size() < 2) {
        OA4_LOG_WARN("ui", "list window {} has no row record to repeat; drawn with its own rows", window.id);
        return out;
    }
    const std::size_t extra = rows - system_menu::list_rows;
    for (std::size_t k = 1; k <= extra; ++k) {
        formats::FmtRecord row = *last;
        row.numbers[1] += static_cast<std::int32_t>(k) * system_menu::list_row_pitch;
        out.records.push_back(std::move(row));
    }
    out.height += static_cast<std::uint32_t>(extra) * static_cast<std::uint32_t>(system_menu::list_row_pitch);
    return out;
}
}  // namespace

std::size_t list_window_rows(std::size_t entries, std::size_t max_rows, std::int32_t window_y,
                             std::int32_t window_height, std::int32_t bottom, bool shrink) noexcept {
    if (shrink && max_rows > system_menu::list_rows && entries < system_menu::list_rows) {
        return std::max(entries, system_menu::list_min_rows);
    }
    if (entries <= system_menu::list_rows || max_rows <= system_menu::list_rows) {
        return system_menu::list_rows;
    }
    const std::int32_t room = bottom - window_y - window_height;
    const std::size_t fit =
        system_menu::list_rows + static_cast<std::size_t>(std::max(0, room / system_menu::list_row_pitch));
    return std::min({entries, max_rows, fit, system_menu::list_max_rows});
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
    if (base == nullptr || (extras.empty() && hidden_items == 0)) {
        return base;
    }
    if (composed_from_ != base || composed_for_ != extras || composed_hidden_ != hidden_items) {
        MenuLetters letters(*base, german_picture ? german_menu_labels() : std::span<const std::string_view>{});
        letters.set_fallback(desktop.resources().fonts.asc16s);
        composed_ = compose_system_menu(*base, extras, letters, desktop.resources().fonts.asc16s, hidden_items);
        composed_from_ = base;
        composed_for_ = extras;
        composed_hidden_ = hidden_items;
    }
    return &composed_;
}

render::Point TitleFlow::subwindow_position(std::uint16_t id) const {
    const std::int32_t slot =
        system_menu_slot(id, menu_open_ ? menu_extras_ : extras, menu_open_ ? menu_hidden_ : hidden_items);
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
    menu_hidden_ = hidden_items;
    menu_table_ = system_menu_table(has_game, menu_extras_, menu_hidden_);
    menu_open_ = true;
    state_ = State::menu;
}

bool TitleFlow::open_list(Desktop& desktop, std::uint16_t item) {
    if (item != system_menu::new_game && item != system_menu::load_game && item != system_menu::save_game) {
        return false;
    }
    if (state_ == State::list_window) {
        close_list(desktop);
        state_ = State::menu;
    }
    const bool clickable = std::ranges::any_of(menu_table_, [item](const HitEntry& e) { return e.id == item; });
    if (!menu_open_ || state_ != State::menu || covered_ || !clickable) {
        OA4_LOG_WARN("ui", "list window of menu item {:#x} not opened: {}", item,
                     !menu_open_ || state_ != State::menu || covered_ ? "the System menu takes no input"
                                                                      : "the item is not in this menu");
        return false;
    }
    open_list_window(desktop, item);
    return true;
}

std::uint16_t TitleFlow::menu_item_at(render::Point at) const {
    if (!menu_open_ || state_ != State::menu || covered_) {
        return 0;
    }
    const std::array<const HitTable*, 1> tables{&menu_table_};
    const auto hit = hit_test(tables, at, {open_menu_x_, system_menu::y});
    return hit ? static_cast<std::uint16_t>(hit->id) : std::uint16_t{0};
}

void TitleFlow::cover() noexcept {
    if (menu_open_ && state_ == State::menu) {
        OA4_LOG_DEBUG("ui", "System menu covered by a sub-window");
        covered_ = true;
    }
}

void TitleFlow::uncover() noexcept {
    if (covered_) {
        OA4_LOG_DEBUG("ui", "System menu active again");
    }
    covered_ = false;
}

void TitleFlow::close_menu(Desktop& desktop) {
    {
        const CursorPause pause(desktop);
        desktop.hover().clear(desktop.canvas());
        desktop.stack().restore(desktop.canvas(), system_menu::background_id, open_menu_x_, system_menu::y);
    }
    menu_open_ = false;
    covered_ = false;
    state_ = State::closed;
}

void TitleFlow::close_list(Desktop& desktop) {
    if (hover_entry_ != kNoEntry) {
        hover_entry_ = kNoEntry;
        if (list_hover) {
            list_hover(kNoEntry, list_item_);
        }
    }
    desktop.close_window(list_window_id_, list_pos_.x, list_pos_.y);
    list_item_ = 0;
    list_top_ = 0;
    list_visible_ = system_menu::list_rows;
    list_scrolls_ = false;
    track_drag_.cancel();
    list_entries_.clear();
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
    // A4.FMT windows 0 NEUES SPIEL, 1 SPIEL LADEN, 2 SPIEL SICHERN (same boxes, 2 is 5 rows shorter).
    list_window_id_ = id == system_menu::new_game ? 0U : id == system_menu::save_game ? 2U : 1U;
    if (on_list_open) {
        on_list_open(id);
    }
    list_item_ = id;
    list_pos_ = subwindow_position(id);
    list_top_ = 0;
    list_entries_ = list_rows ? list_rows(id) : std::vector<std::string>{};
    const auto base_height = static_cast<std::int32_t>(desktop.resources().fmt->window(list_window_id_).height);
    draw_list_window(desktop, list_window_rows(list_entries_.size(), list_max_rows, list_pos_.y, base_height,
                                               list_bottom, list_shrink));
    state_ = State::list_window;
    refresh_list(desktop);
}

void TitleFlow::draw_list_window(Desktop& desktop, std::size_t rows) {
    list_visible_ = std::max<std::size_t>(rows, 1);
    list_scrolls_ = false;
    const formats::FmtWindow& base = desktop.resources().fmt->window(list_window_id_);
    list_extra_width_ =
        list_widen > 0 && list_right > 0
            ? std::clamp(list_right - list_pos_.x - static_cast<std::int32_t>(base.width), std::int32_t{0}, list_widen)
            : 0;
    if (list_visible_ == system_menu::list_rows && list_extra_width_ == 0) {
        list_ = desktop.open_window(list_window_id_, list_pos_.x, list_pos_.y);
        return;
    }
    OA4_LOG_DEBUG("ui", "list window {}: grown to {} rows, {} px wider", list_window_id_, list_visible_,
                  list_extra_width_);
    list_ = desktop.open_window(grown_list_window(base, list_visible_, list_extra_width_), list_pos_.x, list_pos_.y);
}

void TitleFlow::refresh_list(Desktop& desktop, bool to_top) {
    if (state_ != State::list_window || !list_rows) {
        return;
    }
    if (to_top) {
        list_top_ = 0;
    }
    list_entries_ = list_rows(list_item_);
    const std::size_t count = list_entries_.size();
    // Another drive may need another window size (a grown window only for more than ten entries), and a list that no
    // longer scrolls loses its column again.
    const std::int32_t base_height = static_cast<std::int32_t>(desktop.resources().fmt->window(list_window_id_).height);
    if (const std::size_t rows =
            list_window_rows(count, list_max_rows, list_pos_.y, base_height, list_bottom, list_shrink);
        rows != list_visible_ || (list_scrolls_ && count <= rows)) {
        desktop.close_window(list_window_id_, list_pos_.x, list_pos_.y);
        draw_list_window(desktop, rows);
    }
    if (list_drive) {
        draw_list_drive(desktop, list_pos_, list_drive(list_item_));
    }
    if (count > list_visible_ && !list_scrolls_) {
        // Only a list longer than its rows gets the column: vanilla lists stay pixel-identical.
        OA4_LOG_DEBUG("ui", "list window {}: {} entries in {} rows, scroll column added", list_.id, count,
                      list_visible_);
        add_list_scroll_hits(list_.hits, list_visible_);
        list_scrolls_ = true;
    }
    list_top_ = std::min(list_top_, count > list_visible_ ? count - list_visible_ : 0);
    const CursorPause pause(desktop);
    draw_list_rows(desktop, list_, list_pos_, std::span<const std::string>(list_entries_).subspan(list_top_),
                   list_visible_);
    decorate_list(desktop);
    if (list_scrolls_) {
        draw_list_scroll(desktop, list_pos_, list_top_, count, list_visible_, track_drag_.thumb_held());
    }
}

void TitleFlow::decorate_list(Desktop& desktop) const {
    if (!list_decorate) {
        return;
    }
    std::vector<render::Rect> rows;
    for (std::size_t i = 0; i < list_visible_; ++i) {
        const auto id = static_cast<std::int32_t>(system_menu::list_first_row + i);
        for (const HitEntry& e : list_.hits) {
            if (e.kind == kHitOffset && e.id == id) {
                rows.push_back({list_pos_.x + e.x1, list_pos_.y + e.y1, e.x2 - e.x1 + 1, e.y2 - e.y1 + 1});
                break;
            }
        }
    }
    list_decorate(desktop, list_item_, list_top_, rows);
}

void TitleFlow::track_hover(Desktop& desktop) {
    if (!list_hover) {
        return;
    }
    const render::Point p = desktop.input().position();
    std::size_t entry = kNoEntry;
    for (std::size_t i = 0; i < list_visible_ && list_top_ + i < list_entries_.size(); ++i) {
        const auto id = static_cast<std::int32_t>(system_menu::list_first_row + i);
        for (const HitEntry& e : list_.hits) {
            if (e.kind == kHitOffset && e.id == id) {
                if (p.x >= list_pos_.x + e.x1 && p.x <= list_pos_.x + e.x2 && p.y >= list_pos_.y + e.y1 &&
                    p.y <= list_pos_.y + e.y2) {
                    entry = list_top_ + i;
                }
                break;
            }
        }
    }
    if (entry != hover_entry_) {
        hover_entry_ = entry;
        const CursorPause pause(desktop);  // the preview is drawn under the pointer's save-under
        list_hover(entry, list_item_);
    }
}

bool TitleFlow::scroll_list(Desktop& desktop, int rows) {
    if (state_ != State::list_window || !list_scrolls_ || rows == 0) {
        return false;
    }
    const auto last =
        static_cast<std::int64_t>(list_entries_.size() > list_visible_ ? list_entries_.size() - list_visible_ : 0);
    const std::int64_t top = std::clamp(static_cast<std::int64_t>(list_top_) + rows, std::int64_t{0}, last);
    if (top == static_cast<std::int64_t>(list_top_)) {
        return false;
    }
    OA4_LOG_DEBUG("ui", "list window {}: first row {} -> {} of {}", list_.id, list_top_, top, list_entries_.size());
    list_top_ = static_cast<std::size_t>(top);
    const CursorPause pause(desktop);
    const bool hovered = desktop.hover().suspend(desktop.canvas());
    draw_list_rows(desktop, list_, list_pos_, std::span<const std::string>(list_entries_).subspan(list_top_),
                   list_visible_);
    decorate_list(desktop);
    draw_list_scroll(desktop, list_pos_, list_top_, list_entries_.size(), list_visible_, track_drag_.thumb_held());
    desktop.hover().resume(desktop.canvas(), hovered);
    return true;
}

void TitleFlow::show_message(Desktop& desktop, const ResolvedMessage& message) {
    if (state_ != State::message) {
        resume_ = state_ == State::release_wait ? resume_ : state_;
    }
    message_.set_one_click(message_one_click);
    message_.open(desktop, message, &voice);
    state_ = State::message;
}

void TitleFlow::update(Desktop& desktop) {
    if (covered_ && state_ == State::menu) {
        return;  // a sub-window over the menu has the input
    }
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
            if (list_scrolls_) {
                const std::optional<std::size_t> top =
                    track_drag_.follow(desktop.input(), list_pos_, list_scroll_column(list_visible_), list_top_,
                                       list_visible_, list_entries_.size());
                if (top) {
                    static_cast<void>(scroll_list(desktop, static_cast<int>(*top) - static_cast<int>(list_top_)));
                }
                track_drag_.refresh(desktop, list_pos_, list_scroll_column(list_visible_), list_top_, list_visible_,
                                    list_entries_.size());
            }
            track_hover(desktop);
            const std::array<const HitTable*, 1> tables{&list_.hits};
            const PollResult r = desktop.poll({.dx = list_pos_.x, .dy = list_pos_.y, .tables = tables});
            if (r.code == event::escape) {
                close_list(desktop);
                state_ = State::menu;
            } else if (list_scrolls_ && (r.code == system_menu::list_up || r.code == system_menu::list_down)) {
                static_cast<void>(scroll_list(desktop, r.code == system_menu::list_up ? -1 : 1));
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
