#include "oa4/ui/map_frame.hpp"

#include <algorithm>
#include <array>
#include <string>

#include "oa4/core/log.hpp"

namespace oa4::ui {
namespace {

const formats::IndexedImage* find_picture(Desktop& desktop, const std::string& name) {
    const formats::IndexedImage* image =
        desktop.resources().pictures != nullptr ? desktop.resources().pictures->picture(name) : nullptr;
    if (image == nullptr) {
        OA4_LOG_ERROR("ui", "picture {} is not available (map screen frame)", name);
    }
    return image;
}

void draw_extended(Desktop& desktop, const std::string& name, const Extension& ext) {
    if (const formats::IndexedImage* image = find_picture(desktop, name)) {
        draw_picture_extended(desktop.canvas(), *image, ext);
    }
}

}  // namespace

void draw_map_screen(Desktop& desktop, const MapScreenLayout& l, const MapFrameState& s, const ClockNames& names,
                     const std::function<void(Canvas&)>& draw_map_view,
                     const std::function<void(Canvas&)>& draw_satellite) {
    const CursorPause pause(desktop);
    desktop.hover().clear(desktop.canvas());
    draw_extended(desktop, "MENUTTL1.256", l.title);
    desktop.draw_picture("MENUSYS1.256", l.system.x, l.system.y);
    draw_extended(desktop, "MENUDAY.256", l.date);
    if (l.date_gap.w > 0) {
        if (const formats::IndexedImage* day = find_picture(desktop, "MENUDAY.256")) {
            // The bar's left highlight (column 0) opens the gap; the picture's own column 0 becomes plain column 1.
            const render::Rect& g = l.date_gap;
            fill_from_column(desktop.canvas(), *day, 0, {g.x, g.y, 1, g.h});
            fill_from_column(desktop.canvas(), *day, 1, {g.x + 1, g.y, g.w, g.h});
        }
    }
    draw_left_panels(desktop, l, s);
    if (draw_map_view) {
        draw_map_view(desktop.canvas());
    }
    const int stage = std::clamp(s.satellite_stage, 1, 3);
    desktop.draw_picture("MENUSAT" + std::to_string(stage) + ".256", l.satellite_panel.x, l.satellite_panel.y);
    draw_extended(desktop, std::string{"MENUSAT"} + static_cast<char>('A' + stage - 1) + ".256", l.train_panel);
    if (draw_satellite) {
        draw_satellite(desktop.canvas());
    }
    draw_bottom_bar(desktop, l);
    if (desktop.resources().fonts.asc16s != nullptr) {
        draw_status_clock(desktop.canvas(), *desktop.resources().fonts.asc16s, names, s.time, s.hour12, true, 0,
                          l.clock_dx);
    }
}

void draw_left_panels(Desktop& desktop, const MapScreenLayout& l, const MapFrameState& s) {
    if (s.quick_panel) {
        draw_extended(desktop, "MENUQK.256", l.quick_panel);
        if (s.demolish_tool) {
            draw_quick_demolish(desktop.canvas());
        }
        return;
    }
    desktop.draw_picture(s.upper_submenu ? "MENUC1B.256" : "MENUC1A.256", l.upper_panel.x, l.upper_panel.y);
    draw_extended(desktop, std::string{"MENUC"} + (s.lower_alt ? "4" : "3") + (s.lower_submenu ? "B" : "A") + ".256",
                  l.lower_panel);
}

HitTable left_panel_hits(const MapScreenLayout& l, bool quick, bool full_edge, bool demolish) {
    constexpr std::uint16_t kInvert = 11;  // index inversion (ui.md 2.6 style 0)
    // Comfort option: the leftmost columns count as part of the cell (original: buttons from x 2, icons from x 1).
    const std::int32_t edge = full_edge ? 0 : 2;
    HitTable t;
    if (quick) {
        // kind = first tool event - 246; one column of `rows` cells each.
        const auto column = [&](std::int32_t kind, std::int32_t x, std::int32_t w, std::int32_t y, std::int32_t rows) {
            HitEntry e;
            e.kind = kind;
            e.columns = 1;
            e.cell_w = w;
            e.rows = rows;
            e.cell_h = 17;
            e.gap_y = 1;
            e.x0 = x;
            e.y0 = y;
            e.flags = kInvert;
            t.push_back(e);
        };
        // x0 1 already reaches the first pixel column (verified by the tests), so full_edge changes nothing here.
        column(10, 1, 15, 73, 5);    // tools 0..4 (trains)
        column(15, 16, 14, 77, 5);   // tools 5..9 (buses)
        column(20, 1, 15, 178, 10);  // tools 10..19 (BAUEN)
        column(30, 16, 14, 183, 7);  // tools 20..26 (PROJEKT)
        if (demolish) {
            const render::Rect& c = kQuickDemolishCell;
            column(kDemolishToolEvent - 246, c.x, c.w, c.y, 1);  // tool 27 (#81)
        }
    } else {
        const std::int32_t bottom = kLowerPanelY + kPanelHeight + l.lower_panel.extra.h - 1;
        t.push_back(make_box(kHitAbsolute, 0x80, edge, 16, 15, 230, kInvert));
        t.push_back(make_box(kHitAbsolute, 0x82, edge, 232, 15, 335, kInvert));
        t.push_back(make_box(kHitAbsolute, 0x83, edge, 337, 15, bottom, kInvert));
    }
    t.push_back(HitEntry{});
    return t;
}

void draw_bottom_bar(Desktop& desktop, const MapScreenLayout& l) {
    if (const formats::IndexedImage* bar = find_picture(desktop, "MENURPT.256")) {
        const CursorPause pause(desktop);
        fill_from_column(desktop.canvas(), *bar, 0, l.bottom_left_gap);
        draw_picture_extended(desktop.canvas(), *bar, l.bottom_bar);
        // Widescreen with the map left of the bar: the right frame mirrored, so the strip is closed on both sides.
        const render::Rect& f = l.bottom_left_frame;
        const auto last = static_cast<std::int32_t>(bar->width) - 1;
        for (std::int32_t i = 0; i < f.w; ++i) {
            fill_from_column(desktop.canvas(), *bar, last - i, {f.x + i, f.y, 1, f.h});
        }
    }
}

void draw_map_frame(Desktop& desktop, const MapFrameState& state, const ClockNames& names,
                    const std::function<void(Canvas&)>& draw_map_view) {
    draw_map_screen(desktop, compute_map_screen_layout(kClassicScreen, state.satellite_stage), state, names,
                    draw_map_view);
}

// --- the remake's demolish tool (#81) ---

namespace {

// Palette indices of the original's panel pictures (MENUQK, MENUC3B).
constexpr std::uint8_t kPanelInk = 0x0A;    // icons and labels
constexpr std::uint8_t kCellFrame = 0xF2;   // the quick panel cells' frame, the row's shadow
constexpr std::uint8_t kCellFill = 0xFC;    // inside the quick panel cells, the row's icon box
constexpr std::uint8_t kButtonFill = 0x0B;  // the row's label button
constexpr std::int32_t kLastRowTop = 188;   // MENUC3B: the tenth row (Grundstück)
constexpr std::int32_t kBoxEdgeEnd = 209;   // ... and the box edge under it
constexpr std::int32_t kButtonX0 = 22;      // label button inside (canvas x)
constexpr std::int32_t kButtonX1 = 103;
constexpr std::int32_t kIconBoxX0 = 105;  // icon box inside
constexpr std::int32_t kIconBoxX1 = 121;
constexpr std::int32_t kLabelTop = 6;  // the row labels' top below the row's top (Grundstück: rows 194..200 of 188)

// The remake's own icon (#140): a demolition excavator seen from the side, bucket at the left, the boom rising from the
// cab, the cab with its window on the right and the crawler track below; 1-pixel lines like the column's icons.
constexpr std::array<std::string_view, 12> kDemolishIcon{"...###......",  //
                                                         "..#...#.....",  //
                                                         ".#.....#....",  //
                                                         ".#......#...",  //
                                                         "###......#..",  //
                                                         "#.#....#####",  //
                                                         ".#.....#.#.#",  //
                                                         ".......#####",  //
                                                         "...#########",  //
                                                         "..#........#",  //
                                                         "..#.#.#.#..#",  //
                                                         "...########."};

// The rows of the quick panel's right column that move with the PROJEKT label (canvas rows: the picture at y 16).
constexpr std::int32_t kQuickLabelTop = 309;     // picture row 293: the label's area under the Schwebebahn cell
constexpr std::int32_t kQuickLabelBottom = 405;  // picture row 389: the last row of that area the shift keeps
constexpr std::int32_t kQuickColumnX0 = 16;      // the column's inside, without the frame at x 15 and the edge at 31
constexpr std::int32_t kQuickColumnX1 = 30;

// The remake's own letters for the BAUEN row labels (draw_menu_label): 7 rows each, '#' = ink.
struct MenuGlyph {
    char32_t ch;
    std::array<std::string_view, 7> rows;
};
constexpr std::array<MenuGlyph, 13> kMenuGlyphs{{
    {U'A', {"...##...", "..####..", "..#.##..", ".##..##.", ".######.", ".##..##.", "###..###"}},
    {U'D', {"#####..", ".##.##.", ".##..##", ".##..##", ".##..##", ".##.##.", "#####.."}},
    {U'b', {"###....", ".##....", ".#####.", ".##..##", ".##..##", ".##..##", "######."}},
    {U'e', {"......", "......", ".####.", "##..##", "######", "##....", ".#####"}},
    {U'h', {"###.....", ".##.....", ".#####..", ".##..##.", ".##..##.", ".##..##.", "###..###"}},
    {U'i', {".##.", "....", "###.", ".##.", ".##.", ".##.", "####"}},
    {U'l', {"###.", ".##.", ".##.", ".##.", ".##.", ".##.", "####"}},
    {U'm', {"..........", "..........", "########..", ".##.##.##.", ".##.##.##.", ".##.##.##.", "###.##.###"}},
    {U'n', {"........", "........", "###.##..", ".###.##.", ".##..##.", ".##..##.", "###..###"}},
    {U'o', {"......", "......", ".####.", "##..##", "##..##", "##..##", ".####."}},
    {U'r', {".......", ".......", "###.##.", ".###.##", ".##....", ".##....", "####..."}},
    {U's', {"......", "......", ".#####", "##....", ".####.", "....##", "#####."}},
    {U'ß', {".###..", "##.##.", "##.##.", "##.#..", "##..#.", "##.##.", "##.#.."}},
}};
constexpr std::int32_t kMenuSpace = 4;  // advance of a character without a glyph

// The next code point of `s` from `i` (UTF-8 up to two bytes, enough for the labels; anything else is skipped as one
// byte and counts as a space).
char32_t next_char(std::string_view s, std::size_t& i) noexcept {
    const auto b0 = static_cast<unsigned char>(s[i++]);
    if (b0 < 0x80) {
        return b0;
    }
    if ((b0 & 0xE0U) == 0xC0U && i < s.size()) {
        const auto b1 = static_cast<unsigned char>(s[i++]);
        return static_cast<char32_t>(((b0 & 0x1FU) << 6U) | (b1 & 0x3FU));
    }
    return U' ';
}

const MenuGlyph* menu_glyph(char32_t ch) noexcept {
    for (const MenuGlyph& g : kMenuGlyphs) {
        if (g.ch == ch) {
            return &g;
        }
    }
    return nullptr;
}

// Inked columns of a glyph: first and one past the last.
std::pair<std::int32_t, std::int32_t> glyph_columns(const MenuGlyph& g) noexcept {
    std::int32_t first = 64;
    std::int32_t end = 0;
    for (const std::string_view row : g.rows) {
        for (std::size_t c = 0; c < row.size(); ++c) {
            if (row[c] == '#') {
                first = std::min(first, static_cast<std::int32_t>(c));
                end = std::max(end, static_cast<std::int32_t>(c) + 1);
            }
        }
    }
    return {first, std::max(first, end)};
}

}  // namespace

std::int32_t menu_label_width(std::string_view utf8) noexcept {
    std::int32_t w = 0;
    std::size_t i = 0;
    while (i < utf8.size()) {
        const MenuGlyph* g = menu_glyph(next_char(utf8, i));
        if (g == nullptr) {
            w += kMenuSpace;
            continue;
        }
        const auto [first, end] = glyph_columns(*g);
        w += end - first + (i < utf8.size() ? 1 : 0);
    }
    return w;
}

void draw_menu_label(Canvas& canvas, std::string_view utf8, std::int32_t x, std::int32_t y, std::uint8_t ink) noexcept {
    std::size_t i = 0;
    while (i < utf8.size()) {
        const char32_t ch = next_char(utf8, i);
        const MenuGlyph* g = menu_glyph(ch);
        if (g == nullptr) {
            OA4_LOG_TRACE("ui", "menu label: no glyph for U+{:04X}", static_cast<std::uint32_t>(ch));
            x += kMenuSpace;
            continue;
        }
        const auto [first, end] = glyph_columns(*g);
        for (std::size_t r = 0; r < g->rows.size(); ++r) {
            const std::string_view row = g->rows[r];
            for (std::int32_t c = first; c < end && c < static_cast<std::int32_t>(row.size()); ++c) {
                if (row[static_cast<std::size_t>(c)] == '#') {
                    canvas.pixel(x + c - first, y + static_cast<std::int32_t>(r), ink);
                }
            }
        }
        x += end - first + 1;
    }
}

bool demolish_row_fits(const MapScreenLayout& l) noexcept {
    // The copied box edge ends at kDemolishRowY + 21; the panel's own two bottom rows must stay below it.
    const std::int32_t bottom = kLowerPanelY + kPanelHeight + l.lower_panel.extra.h - 1;
    return kDemolishRowY + (kBoxEdgeEnd - kLastRowTop) < bottom - 1;
}

void draw_demolish_icon(Canvas& canvas, std::int32_t x, std::int32_t y, std::uint8_t ink) noexcept {
    for (std::size_t row = 0; row < kDemolishIcon.size(); ++row) {
        const std::string_view line = kDemolishIcon[row];
        for (std::size_t col = 0; col < line.size(); ++col) {
            if (line[col] == '#') {
                canvas.pixel(x + static_cast<std::int32_t>(col), y + static_cast<std::int32_t>(row), ink);
            }
        }
    }
}

void draw_quick_demolish(Canvas& canvas) noexcept {
    // The PROJEKT label's area one cell pitch down (bottom-up: the source and target rows overlap).
    const render::Framebuffer8& fb = canvas.framebuffer();
    for (std::int32_t y = kQuickLabelBottom; y >= kQuickLabelTop; --y) {
        if (y + kQuickLabelShift >= fb.height()) {
            continue;
        }
        for (std::int32_t x = kQuickColumnX0; x <= kQuickColumnX1 && x < fb.width(); ++x) {
            canvas.pixel(x, y + kQuickLabelShift, fb.at({x, y}));
        }
    }
    const render::Rect& c = kQuickDemolishCell;
    canvas.box(c.x, c.y, c.x + c.w - 1, c.y + c.h - 1, kCellFill);
    canvas.outline(c.x - 1, c.y - 1, c.x + c.w, c.y + c.h, kCellFrame);
    draw_demolish_icon(canvas, c.x + 1, c.y + 2, kPanelInk);
}

void draw_demolish_row(Canvas& canvas, const formats::IndexedImage& menu, std::string_view label) noexcept {
    if (menu.width < static_cast<std::uint32_t>(kIconBoxX1 + 1) ||
        menu.height <= static_cast<std::uint32_t>(kBoxEdgeEnd)) {
        OA4_LOG_WARN("ui", "BAUEN picture is {}x{}; the demolish row is not drawn", menu.width, menu.height);
        return;
    }
    const std::int32_t shift = kDemolishRowY - (kLowerPanelY + kLastRowTop);
    for (std::int32_t r = kLastRowTop; r <= kBoxEdgeEnd; ++r) {
        for (std::int32_t x = 0; x < static_cast<std::int32_t>(menu.width); ++x) {
            canvas.pixel(x, kLowerPanelY + r + shift,
                         menu.pixels[static_cast<std::size_t>(r) * menu.width + static_cast<std::size_t>(x)]);
        }
    }
    const std::int32_t y = kDemolishRowY;
    canvas.box(kButtonX0, y + 2, kButtonX1, y + 15, kButtonFill);  // the copied label goes
    canvas.box(kIconBoxX0, y, kIconBoxX1, y + 17, kCellFill);      // and the copied icon
    const std::int32_t w = menu_label_width(label);
    const std::int32_t x = kButtonX0 + std::max(0, (kButtonX1 - kButtonX0 + 1 - w) / 2);
    draw_menu_label(canvas, label, x, y + kLabelTop, kPanelInk);
    draw_demolish_icon(canvas, kIconBoxX0 + 2, y + 2, kPanelInk);
}

}  // namespace oa4::ui
