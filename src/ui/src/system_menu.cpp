#include "oa4/ui/system_menu.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <map>

#include "oa4/core/log.hpp"

namespace oa4::ui {
namespace {

namespace sm = system_menu;

// Inside an item button: the rows that hold the letters (relative to the button top) and the columns searched for
// them. Column 10 is plain button grey on every row (MENUSYS2.256: left edge at 8/9, the longest label starts at 14).
constexpr std::int32_t kTextTop = 3;
constexpr std::int32_t kTextRows = 13;
constexpr std::int32_t kBackgroundColumn = 10;
constexpr std::int32_t kFirstColumn = 11;
constexpr std::int32_t kLastColumn = 133;
constexpr std::int32_t kButtonX = 8;  // item buttons span x 8..135
constexpr std::int32_t kButtonW = 128;
constexpr std::int32_t kMaxLabelWidth = 124;
constexpr std::int32_t kOptionsRow = 3;  // the button the remake items are copied from
constexpr std::int32_t kFallbackRows = 10;
constexpr std::int32_t kFallbackWidth = 8;
constexpr std::int32_t kWordGap = 4;  // empty columns between two words (letters are 0..2 apart)

constexpr std::array<std::string_view, 8> kGermanLabels{"NEUES SPIEL", "SPIEL LADEN", "SPIEL SICHERN", "OPTIONEN",
                                                        "SPIELINFO",   "SPIELTAKT",   "PAUSE PROG.",   "BEENDEN"};

std::int32_t item_top(std::int32_t slot) noexcept {
    return sm::first_item_y + sm::item_pitch * slot;
}

std::uint8_t px(const formats::IndexedImage& image, std::int32_t x, std::int32_t y) noexcept {
    return image.pixels[static_cast<std::size_t>(y) * image.width + static_cast<std::size_t>(x)];
}

// Inside the text rows of a button every pixel that differs from the row's button grey belongs to a letter (the
// letters use more than one dark index).
bool is_ink(const formats::IndexedImage& image, std::int32_t x, std::int32_t y) noexcept {
    return px(image, x, y) != px(image, kBackgroundColumn, y);
}

bool valid_menu_picture(const formats::IndexedImage& p) noexcept {
    return p.width >= static_cast<std::uint32_t>(sm::width) && p.height >= static_cast<std::uint32_t>(sm::height) &&
           p.pixels.size() >= static_cast<std::size_t>(p.width) * p.height;
}

}  // namespace

std::span<const std::string_view> german_menu_labels() noexcept {
    return kGermanLabels;
}

std::vector<std::uint16_t> system_menu_order(std::span<const MenuItem> extras, std::uint8_t hidden) {
    std::vector<std::uint16_t> order;
    for (std::int32_t i = 0; i < sm::original_items; ++i) {
        const auto id = static_cast<std::uint16_t>(sm::new_game + i);
        for (const MenuItem& m : extras) {
            if (m.before == id) {
                order.push_back(m.id);
            }
        }
        if ((hidden & menu_item_bit(id)) == 0) {
            order.push_back(id);
        }
    }
    return order;
}

std::int32_t system_menu_slot(std::uint16_t id, std::span<const MenuItem> extras, std::uint8_t hidden) {
    const std::vector<std::uint16_t> order = system_menu_order(extras, hidden);
    const auto it = std::ranges::find(order, id);
    return it == order.end() ? -1 : static_cast<std::int32_t>(it - order.begin());
}

std::int32_t system_menu_height(std::size_t extras, std::uint8_t hidden) noexcept {
    return sm::height + sm::item_pitch * (static_cast<std::int32_t>(extras) - std::popcount(hidden));
}

HitTable system_menu_table(bool has_game, std::span<const MenuItem> extras, std::uint8_t hidden) {
    const std::int32_t shift = system_menu_height(extras.size(), hidden) - sm::height;
    HitTable t;
    if (has_game) {
        t.push_back(make_box(kHitOffset, 0x88, 8, 172 + shift, 135, 191 + shift, kFlagHoverGrey));
    }
    const std::vector<std::uint16_t> order = system_menu_order(extras, hidden);
    for (std::size_t slot = 0; slot < order.size(); ++slot) {
        const std::uint16_t id = order[slot];
        const bool remake = id > sm::quit;
        const bool always = remake || id == sm::new_game || id == sm::load_game || id == sm::options ||
                            id == sm::speed || id == sm::quit;
        if (always || has_game) {
            const std::int32_t top = item_top(static_cast<std::int32_t>(slot));
            t.push_back(make_box(kHitOffset, id, 8, top, 135, top + 17, kFlagHoverGrey));
        }
    }
    t.push_back(HitEntry{});
    return t;
}

render::Point system_menu_slot_position(std::int32_t slot, std::int32_t menu_x, std::int32_t menu_y) {
    return {((menu_x - 1) / 16) * 16, (((slot + sm::new_game) * 20 + menu_y - 3156) / 16) * 16};
}

render::Point system_menu_subwindow_position(std::uint16_t id, std::int32_t menu_x, std::int32_t menu_y) {
    return system_menu_slot_position(static_cast<std::int32_t>(id) - sm::new_game, menu_x, menu_y);
}

// --- letters of the menu picture -----------------------------------------------------------------------------------

MenuLetters::MenuLetters(const formats::IndexedImage& picture, std::span<const std::string_view> labels) {
    if (!valid_menu_picture(picture)) {
        OA4_LOG_WARN("ui", "menu picture {}x{} is smaller than 144x192: no letters taken", picture.width,
                     picture.height);
        return;
    }
    rows_ = kTextRows;
    // The text colour: the most frequent non-background index inside the labelled buttons.
    std::map<std::uint8_t, int> counts;
    const auto n = static_cast<std::int32_t>(std::min<std::size_t>(labels.size(), sm::original_items));
    for (std::int32_t k = 0; k < n; ++k) {
        for (std::int32_t r = 0; r < kTextRows; ++r) {
            const std::int32_t y = item_top(k) + kTextTop + r;
            const std::uint8_t bg = px(picture, kBackgroundColumn, y);
            for (std::int32_t x = kFirstColumn; x <= kLastColumn; ++x) {
                const std::uint8_t v = px(picture, x, y);
                counts[v] += v != bg ? 1 : 0;
            }
        }
    }
    const auto best = std::ranges::max_element(counts, {}, &std::pair<const std::uint8_t, int>::second);
    if (best == counts.end() || best->second == 0) {
        OA4_LOG_DEBUG("ui", "menu picture has no text pixels: no letters taken");
        return;
    }
    text_index_ = best->first;

    std::map<std::int32_t, int> gaps;
    std::map<std::int32_t, int> spaces;
    for (std::int32_t k = 0; k < n; ++k) {
        const std::int32_t top = item_top(k) + kTextTop;
        // Runs of columns with text pixels.
        std::vector<std::pair<std::int32_t, std::int32_t>> runs;
        for (std::int32_t x = kFirstColumn; x <= kLastColumn; ++x) {
            bool text = false;
            for (std::int32_t r = 0; r < kTextRows && !text; ++r) {
                text = is_ink(picture, x, top + r);
            }
            if (!text) {
                continue;
            }
            if (!runs.empty() && runs.back().second == x - 1) {
                runs.back().second = x;
            } else {
                runs.emplace_back(x, x);
            }
        }
        const std::string_view label = labels[static_cast<std::size_t>(k)];
        const auto letters = static_cast<std::size_t>(std::ranges::count_if(label, [](char c) { return c != ' '; }));
        // A full stop may touch the letter before it ("PROG."): split off the columns that have ink only low down.
        if (runs.size() + 1 == letters && label.ends_with('.') && !runs.empty()) {
            auto& last = runs.back();
            std::int32_t split = last.second;
            while (split >= last.first) {
                bool high = false;
                for (std::int32_t r = 0; r < kTextRows - 5 && !high; ++r) {
                    high = is_ink(picture, split, top + r);
                }
                if (high) {
                    break;
                }
                --split;  // ends at first - 1 when the run has no high ink: nothing to split
            }
            if (split > last.first && split < last.second) {
                const std::int32_t end = last.second;
                last.second = split;
                runs.emplace_back(split + 1, end);
            }
        }
        // One (character, run) pair per letter taken from this label, with whether it follows its neighbour directly.
        struct Taken {
            char c;
            std::int32_t x1, x2;
            bool after_space;
            bool has_prev;
            std::int32_t prev_end;
        };
        std::vector<Taken> taken;
        const auto take_word = [&](std::string_view word, std::size_t first_run, bool after_space, bool has_prev) {
            for (std::size_t i = 0; i < word.size(); ++i) {
                const auto [x1, x2] = runs[first_run + i];
                taken.push_back({word[i], x1, x2, i == 0 && after_space, i > 0 || has_prev,
                                 first_run + i > 0 ? runs[first_run + i - 1].second : 0});
            }
        };
        if (runs.size() == letters) {
            std::size_t run = 0;
            bool after_space = false;
            for (std::size_t pos = 0; pos < label.size();) {
                if (label[pos] == ' ') {
                    after_space = true;
                    ++pos;
                    continue;
                }
                const std::size_t end = std::min(label.find(' ', pos), label.size());
                take_word(label.substr(pos, end - pos), run, after_space, run > 0);
                run += end - pos;
                after_space = false;
                pos = end;
            }
        } else {
            // Serifs of two letters can touch ("PAUSE"): then only the words whose runs are all separate are used.
            // Words are told apart by the wide gap of a space.
            std::vector<std::string_view> words;
            for (std::size_t pos = 0; pos < label.size();) {
                const std::size_t end = std::min(label.find(' ', pos), label.size());
                if (end > pos) {
                    words.push_back(label.substr(pos, end - pos));
                }
                pos = end + 1;
            }
            std::vector<std::pair<std::size_t, std::size_t>> groups;  // first run, run count
            for (std::size_t r = 0; r < runs.size(); ++r) {
                if (r == 0 || runs[r].first - runs[r - 1].second - 1 >= kWordGap) {
                    groups.emplace_back(r, 1);
                } else {
                    ++groups.back().second;
                }
            }
            if (groups.size() != words.size()) {
                OA4_LOG_DEBUG("ui", "menu item {}: {} letter runs for '{}' ({} letters), skipped", k, runs.size(),
                              std::string{label}, letters);
                continue;
            }
            for (std::size_t w = 0; w < words.size(); ++w) {
                if (groups[w].second == words[w].size()) {
                    take_word(words[w], groups[w].first, w > 0, w > 0);
                }
            }
        }
        for (const Taken& t : taken) {
            if (t.has_prev && t.prev_end != 0) {
                (t.after_space ? spaces : gaps)[t.x1 - t.prev_end - 1]++;
            }
            Letter& l = letters_[static_cast<unsigned char>(t.c)];
            if (l.width > 0) {
                continue;  // the first occurrence wins
            }
            l.width = t.x2 - t.x1 + 1;
            l.ink.assign(static_cast<std::size_t>(l.width * kTextRows), -1);
            for (std::int32_t r = 0; r < kTextRows; ++r) {
                for (std::int32_t x = t.x1; x <= t.x2; ++x) {
                    if (is_ink(picture, x, top + r)) {
                        l.ink[static_cast<std::size_t>(r * l.width + x - t.x1)] = px(picture, x, top + r);
                    }
                }
            }
        }
    }
    // The usual gap; for a space the smallest gap seen (a wider one comes from narrow letters next to it).
    if (!gaps.empty()) {
        gap_ = std::ranges::max_element(gaps, {}, &std::pair<const std::int32_t, int>::second)->first;
    }
    if (!spaces.empty()) {
        space_ = spaces.begin()->first;
    }
    OA4_LOG_DEBUG("ui", "menu letters: {} letters, text index {:#x}, gap {}, space {}", letter_count(), text_index_,
                  gap_, space_);
}

std::size_t MenuLetters::letter_count() const noexcept {
    return static_cast<std::size_t>(std::ranges::count_if(letters_, [](const Letter& l) { return l.width > 0; }));
}

void MenuLetters::set_fallback(const formats::BitmapFont* font) noexcept {
    fallback_ = font;
}

std::int32_t MenuLetters::letter_width(char c) const noexcept {
    const std::int32_t w = letters_[static_cast<unsigned char>(c)].width;
    return w > 0 || fallback_ == nullptr ? w : kFallbackWidth;
}

std::pair<std::int32_t, std::int32_t> MenuLetters::spacing(std::string_view label) const {
    if (width_with(label, gap_, space_) <= kMaxLabelWidth) {
        return {gap_, space_};
    }
    // Too wide: one column less between letters, as the serifs then just touch.
    return {std::max(0, gap_ - 1), std::max(3, space_ - 3)};
}

std::int32_t MenuLetters::width(std::string_view label) const {
    const auto [gap, space] = spacing(label);
    return width_with(label, gap, space);
}

std::int32_t MenuLetters::width_with(std::string_view label, std::int32_t gap, std::int32_t space_cols) const {
    std::int32_t w = 0;
    bool first = true;
    bool space = false;
    for (const char c : label) {
        if (c == ' ') {
            space = true;
            continue;
        }
        if (!first) {
            w += space ? space_cols : gap;
        }
        w += letter_width(c);
        first = false;
        space = false;
    }
    return w;
}

bool MenuLetters::can_write(std::string_view label) const {
    const bool known = std::ranges::all_of(label, [this](char c) { return c == ' ' || letter_width(c) > 0; });
    return known && letter_count() > 0 && !label.empty() && width(label) <= kMaxLabelWidth;
}

void MenuLetters::write(Canvas& canvas, std::string_view label, std::int32_t x, std::int32_t top) const {
    const auto [gap, space_cols] = spacing(label);
    bool first = true;
    bool space = false;
    for (const char c : label) {
        if (c == ' ') {
            space = true;
            continue;
        }
        if (!first) {
            x += space ? space_cols : gap;
        }
        const Letter& l = letters_[static_cast<unsigned char>(c)];
        if (l.width == 0) {
            // A letter the picture does not have: the ASC16S glyph, its 10 rows ending on the picture's base line.
            if (fallback_ != nullptr) {
                canvas.glyph_transparent(*fallback_, static_cast<std::uint8_t>(c), x, top + 1, text_index_,
                                         kFallbackRows);
            }
            x += letter_width(c);
            first = false;
            space = false;
            continue;
        }
        for (std::int32_t r = 0; r < rows_; ++r) {
            for (std::int32_t dx = 0; dx < l.width; ++dx) {
                if (const std::int16_t v = l.ink[static_cast<std::size_t>(r * l.width + dx)]; v >= 0) {
                    canvas.pixel(x + dx, top + r, static_cast<std::uint8_t>(v));
                }
            }
        }
        x += l.width;
        first = false;
        space = false;
    }
}

// --- the composed picture ------------------------------------------------------------------------------------------

formats::IndexedImage compose_system_menu(const formats::IndexedImage& picture, std::span<const MenuItem> extras,
                                          const MenuLetters& letters, const formats::BitmapFont* fallback,
                                          std::uint8_t hidden) {
    if ((extras.empty() && hidden == 0) || !valid_menu_picture(picture)) {
        return picture;
    }
    const std::vector<std::uint16_t> order = system_menu_order(extras, hidden);
    const auto rows = static_cast<std::int32_t>(order.size());
    const auto w = static_cast<std::int32_t>(picture.width);
    const std::int32_t tail_from = item_top(sm::original_items);  // the SYSTEM caption rows
    const std::int32_t tail = static_cast<std::int32_t>(picture.height) - tail_from;
    const std::int32_t h = item_top(rows) + tail;
    render::Framebuffer8 fb({w, h}, 0);
    Canvas c(fb);
    const auto copy_rows = [&](std::int32_t from, std::int32_t count, std::int32_t to) {
        for (std::int32_t r = 0; r < count; ++r) {
            for (std::int32_t x = 0; x < w; ++x) {
                c.pixel(x, to + r, px(picture, x, from + r));
            }
        }
    };
    copy_rows(0, item_top(0), 0);
    copy_rows(tail_from, tail, item_top(rows));
    for (std::int32_t slot = 0; slot < rows; ++slot) {
        const std::int32_t top = item_top(slot);
        const std::uint16_t id = order[static_cast<std::size_t>(slot)];
        if (id <= sm::quit) {
            copy_rows(item_top(id - sm::new_game), sm::item_pitch, top);
            continue;
        }
        const auto item = std::ranges::find(extras, id, &MenuItem::id);
        copy_rows(item_top(kOptionsRow), sm::item_pitch, top);
        // Erase the Optionen label: the text rows become the button grey of their row.
        for (std::int32_t r = 0; r < kTextRows; ++r) {
            const std::int32_t y = top + kTextTop + r;
            c.box(kFirstColumn, y, kLastColumn, y, fb.at({kBackgroundColumn, y}));
        }
        const std::string& label = item->label;
        if (letters.can_write(label)) {
            letters.write(c, label, kButtonX + (kButtonW - letters.width(label)) / 2, top + kTextTop);
        } else if (fallback != nullptr) {
            const auto len = static_cast<std::int32_t>(label.size());
            std::int32_t x = kButtonX + (kButtonW - 8 * len + 1) / 2;
            for (const char ch : label) {
                c.glyph_transparent(*fallback, static_cast<std::uint8_t>(ch), x, top + kTextTop + 1,
                                    letters.text_index(), kFallbackRows);
                x += 8;
            }
            OA4_LOG_DEBUG("ui", "menu item '{}' written with ASC16S (letters missing in the menu picture)", label);
        }
    }
    formats::IndexedImage out{static_cast<std::uint32_t>(w), static_cast<std::uint32_t>(h), {}};
    out.pixels.assign(fb.pixels().begin(), fb.pixels().end());
    return out;
}

}  // namespace oa4::ui
