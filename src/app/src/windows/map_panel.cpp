// The right panel of a map window: written from docs/spec/ui.md 4.4 and formats/maps.md "Satellite map" (clean room,
// ADR 0009).
#include "oa4/app/windows/map_panel.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>

#include "oa4/core/log.hpp"
#include "oa4/formats/font.hpp"
#include "oa4/ui/number_print.hpp"

namespace oa4::app {

std::optional<PanelAction> decode_panel_event(std::uint16_t code, bool dual, bool triple) noexcept {
    using K = PanelAction::Kind;
    if (triple && code >= panel::kWindow2Offset) {
        // Window 2 (Modern, #187): window 0's codes + 0x700, its two dual buttons are the split and [] buttons.
        const auto w0 = static_cast<std::uint16_t>(code - panel::kWindow2Offset);
        if (w0 == panel::dual_on || w0 == panel::dual_off) {
            return PanelAction{K::split, 2, w0 == panel::dual_on ? -1 : 1};
        }
        std::optional<PanelAction> a = decode_panel_event(w0, false);
        if (a) {
            a->window = 2;
        }
        return a;
    }
    if (code >= panel::smaller && code <= panel::larger) {
        return PanelAction{K::stage, 0, code};
    }
    if (code >= panel::display && code <= panel::fast) {
        return PanelAction{K::button, 0, code};
    }
    if (code == panel::sat_map || code == panel::sat_bar) {
        return PanelAction{code == panel::sat_map ? K::sat_map : K::sat_bar, 0, 0};
    }
    if (code >= panel::pad_first && code <= panel::pad_first + 8) {
        return PanelAction{K::pad, 0, code};
    }
    if (code == panel::step_plus || code == panel::step_minus) {
        return PanelAction{K::step, 0, code == panel::step_plus ? 1 : -1};
    }
    if (!dual) {
        return std::nullopt;  // 3df6:13c4 handles the window-1 codes only while DS:0x0EAA != 0
    }
    const std::uint16_t w0 = static_cast<std::uint16_t>(code - panel::kWindow1Offset);
    if (code >= panel::smaller + panel::kWindow1Offset && code <= panel::larger + panel::kWindow1Offset) {
        return PanelAction{K::stage, 1, w0};
    }
    if (code == panel::split_left || code == panel::split_right) {
        return PanelAction{K::split, 1, code == panel::split_left ? -1 : 1};
    }
    if (code >= panel::display + panel::kWindow1Offset && code <= panel::fast + panel::kWindow1Offset) {
        return PanelAction{K::button, 1, w0};
    }
    if (code == panel::sat_map_1 || code == panel::sat_bar_1) {
        return PanelAction{code == panel::sat_map_1 ? K::sat_map : K::sat_bar, 1, 0};
    }
    if (code >= panel::pad_first_1 && code <= panel::pad_first_1 + 8) {
        return PanelAction{K::pad, 1, panel::pad_first + (code - panel::pad_first_1)};
    }
    if (code == panel::step_plus + 2 || code == panel::step_minus + 2) {
        return PanelAction{K::step, 1, code == panel::step_plus + 2 ? 1 : -1};
    }
    return std::nullopt;
}

bool apply_stage_event(MapWindowView& view, std::uint16_t code) noexcept {
    const int before = view.stage;
    if (code == panel::larger && view.stage < 3) {
        view.last_stage = ++view.stage;
    } else if (code == panel::toggle) {
        // From stage 1 back to the last stage set with the arrows (3 if that is 1), from any other stage to 1.
        if (view.stage == 1) {
            view.stage = view.last_stage == 1 ? 3 : view.last_stage;
        } else {
            view.stage = 1;
        }
    } else if (code == panel::smaller && view.stage > 1) {
        view.last_stage = --view.stage;
    }
    return view.stage != before;
}

bool apply_step_event(MapWindowView& view, int delta) noexcept {
    view.step += delta;
    if (view.step < 1) {
        view.step = 1;
        return false;
    }
    if (view.step > render::kMaxScrollStep) {
        view.step = render::kMaxScrollStep;
        return false;
    }
    return true;
}

namespace {

constexpr std::uint16_t kHoverInvert = 12;  // style 0: index inversion (ui.md 2.6)
constexpr std::uint16_t kHoverBmp = 11;
constexpr std::array<std::int32_t, 3> kSatBoxRight{35, 75, 138};

}  // namespace

ui::HitTable panel_hit_table(int window, const PanelGeometry& g) {
    using ui::make_box;
    const auto abs = ui::kHitAbsolute;
    const bool w1 = window == 1;
    const bool w2 = window == 2;
    const auto code = [w1, w2](std::uint16_t c) {
        return static_cast<std::int32_t>(w2 ? c + panel::kWindow2Offset : (w1 ? c + panel::kWindow1Offset : c));
    };
    const auto own = [w2](std::uint16_t c) {  // window 2's code of a code that window 1 has its own one for
        return static_cast<std::int32_t>(w2 ? c + panel::kWindow2Offset : c);
    };
    const std::int32_t s = g.x_sat;
    const std::int32_t x2 = g.wide_box && g.stage == 3
                                ? render::kWideBoxRight
                                : kSatBoxRight[static_cast<std::size_t>(std::clamp(g.stage, 1, 3) - 1)];
    ui::HitTable t;
    t.push_back(make_box(abs, code(panel::smaller), s + 2, 22, s + 16, 44, kHoverInvert));
    t.push_back(make_box(abs, code(panel::toggle), s + 2, 45, s + 16, 130, kHoverInvert));
    t.push_back(make_box(abs, code(panel::larger), s + 2, 131, s + 16, 153, kHoverInvert));
    t.push_back(make_box(abs, w1 ? panel::sat_map_1 : own(panel::sat_map), s + 18, 23, s + x2, 143));
    t.push_back(make_box(abs, w1 ? panel::sat_bar_1 : own(panel::sat_bar), s + 18, 145, s + x2, 152));
    const std::int32_t c = g.column;
    const std::int32_t pad = w1 ? panel::pad_first_1 : own(panel::pad_first);
    // The pad (0x37 0x38 0x39 / 0x34 0x36 / 0x31 0x32 0x33), the centre has no box.
    constexpr std::array<std::array<std::int32_t, 2>, 3> kPadX{{{7, 16}, {19, 28}, {32, 41}}};
    constexpr std::array<std::array<std::int32_t, 2>, 3> kPadY{{{184, 206}, {209, 230}, {233, 253}}};
    for (int row = 0; row < 3; ++row) {
        for (int col = 0; col < 3; ++col) {
            if (row == 1 && col == 1) {
                continue;
            }
            const int digit = (2 - row) * 3 + col + 1;  // 7 8 9 / 4 6 / 1 2 3
            const auto& px = kPadX[static_cast<std::size_t>(col)];
            const auto& py = kPadY[static_cast<std::size_t>(row)];
            t.push_back(make_box(abs, pad + digit - 1, c + px[0], py[0], c + px[1], py[1], kHoverInvert));
        }
    }
    for (int i = 0; i < 4; ++i) {  // display, 180 degrees, level, codes
        t.push_back(make_box(abs, code(static_cast<std::uint16_t>(panel::display + i)), c + 6, 358 + 18 * i, c + 22,
                             374 + 18 * i, kHoverInvert));
    }
    t.push_back(make_box(abs, code(panel::dual_on), c + 26, 367, c + 40, 383, kHoverInvert));
    t.push_back(make_box(abs, code(panel::dual_off), c + 26, 385, c + 40, 401, kHoverInvert));
    t.push_back(make_box(abs, code(panel::fast), c + (g.trim_fast_edge ? 26 : 25), 403, c + 40, 419, kHoverInvert));
    t.push_back(
        make_box(abs, w1 ? panel::step_plus + 2 : own(panel::step_plus), c + 6, 280, c + 21, 294, kHoverInvert));
    t.push_back(
        make_box(abs, w1 ? panel::step_minus + 2 : own(panel::step_minus), c + 25, 280, c + 40, 294, kHoverInvert));
    if (window == 0 || g.bmp) {
        t.push_back(make_box(abs, panel::bmp, c + 6, 329, c + 40, 343, kHoverBmp));  // Classic window 1: id 0, no box
    }
    if (g.edge_right) {
        // #311: the boxes of the right column's last pixel columns (c + 42 .. 47 are dead in the original) take the
        // click too, without a highlight of their own (the original box keeps its hover look).
        const std::size_t n = t.size();
        for (std::size_t i = 0; i < n; ++i) {
            const ui::HitEntry e = t[i];
            if (e.x1 >= c + 6 && e.x2 >= c + 32 && e.x2 < c + kPanelColumn - 1) {
                t.push_back(make_box(abs, static_cast<std::int32_t>(e.id), e.x2 + 1, e.y1, c + kPanelColumn - 1, e.y2));
            }
        }
    }
    t.push_back(ui::HitEntry{});
    return t;
}

std::optional<TripleSplit> triple_split(std::int32_t left, std::int32_t right, std::int32_t width1,
                                        std::int32_t width2) noexcept {
    const std::int32_t view = (right - left - width1 - width2) / 3;
    if (view < kTripleMinView) {
        return std::nullopt;
    }
    TripleSplit t;
    t.panel2 = left + view;
    t.split2 = t.panel2 + width2;
    t.panel1 = t.split2 + view;
    t.split1 = t.panel1 + width1;
    return t;
}

void draw_movement_index(ui::Canvas& canvas, const formats::BitmapFont& font, std::int32_t right_edge, int value) {
    canvas.box(right_edge - 28, 300, right_edge - 14, 312, kMovementIndexBox);
    const std::string cells = ui::number_cells(value, 2, ui::number_format::count);
    for (std::int32_t i = 0; i < 2; ++i) {
        const auto pos = static_cast<std::size_t>(i);
        const char ch = pos < cells.size() ? cells[cells.size() - 1 - pos] : ' ';
        canvas.glyph_inverse(font, static_cast<std::uint8_t>(ch), right_edge - 20 - 8 * i, 299, kMovementIndexBox, 14);
    }
}

// --- satellite --------------------------------------------------------------------------------------------------

void SatelliteView::draw(render::Framebuffer8& fb, const render::SatelliteMap& sat, const world::MapData& map,
                         const render::SatelliteGeometry& g, MapWindowView& view, render::Point camera,
                         render::Rect view_rect) {
    geometry_ = g;
    view.sat_scroll = sat.draw_bar(fb, g, view.sat_scroll);
    sat.draw_rows(fb, map, g, view.sat_scroll);
    marker_ = render::satellite_marker(g, view.sat_scroll, camera, view_rect, view.zoom);
    render::SatelliteMap::xor_rect(fb, g, *marker_);
    hover_.reset();
    drawn_ = true;
}

void SatelliteView::move_marker(render::Framebuffer8& fb, render::Point camera, int sat_scroll, int zoom,
                                render::Rect view_rect) {
    if (!drawn_) {
        return;
    }
    const render::SatelliteRect next = render::satellite_marker(geometry_, sat_scroll, camera, view_rect, zoom);
    if (marker_ == next) {
        return;
    }
    if (marker_) {
        render::SatelliteMap::xor_rect(fb, geometry_, *marker_);
    }
    render::SatelliteMap::xor_rect(fb, geometry_, next);
    marker_ = next;
}

bool SatelliteView::hover(render::Framebuffer8& fb, std::optional<render::Point> cursor, int zoom,
                          render::Rect view_rect, const world::SatelliteTables* tables) {
    if (!drawn_) {
        return false;
    }
    std::optional<render::SatelliteRect> next;
    bool bar = false;
    if (cursor && render::satellite_in_box(geometry_, *cursor)) {
        next = render::satellite_hover(geometry_, *cursor, view_rect, zoom);
    } else if (cursor && tables != nullptr && render::satellite_in_bar(geometry_, *cursor)) {
        next = render::satellite_bar_hover(geometry_, *tables, *cursor);
        bar = true;
    }
    if (next == hover_ && bar == hover_bar_) {
        return false;
    }
    xor_hover(fb);
    hover_ = next;
    hover_bar_ = bar;
    xor_hover(fb);
    return true;
}

void SatelliteView::clear_hover(render::Framebuffer8& fb) {
    if (drawn_) {
        xor_hover(fb);
    }
    hover_.reset();
    hover_bar_ = false;
}

void SatelliteView::xor_hover(render::Framebuffer8& fb) const {
    if (!hover_) {
        return;
    }
    const render::SatelliteGeometry& g = geometry_;
    if (hover_bar_) {
        render::SatelliteMap::xor_rect(fb, {g.x1, g.bar_y1, g.x2, g.bar_y2}, *hover_, render::kSatelliteBarHoverXor);
    } else {
        render::SatelliteMap::xor_rect(fb, {g.x1, g.y1, g.x2, g.y2}, *hover_, render::kSatelliteHoverXor);
    }
}

// --- codes ------------------------------------------------------------------------------------------------------

std::int32_t online_id(std::uint32_t drive_serial) noexcept {
    const auto low = static_cast<std::uint16_t>(drive_serial & 0xFFFFU);
    const auto high = static_cast<std::uint16_t>(drive_serial >> 16U);
    const auto diff = static_cast<std::uint16_t>(high - low);
    return static_cast<std::int32_t>(diff % 99999U);
}

render::Point follow_cell(render::Rect view, std::int32_t rows_h, int zoom, int x, int y, int level) noexcept {
    const std::int32_t cols = (view.w / 32) * zoom;
    const std::int32_t rows = (rows_h / 8) * zoom;
    return {((32 - view.x) / 32) * zoom + x - (cols / 2) - 1, y - (2 * (level & 15)) - (rows / 2)};
}

std::int32_t end_code(unsigned scenario_word, bool lost, unsigned year, unsigned majorities, std::uint32_t profit,
                      sim::Currency currency) noexcept {
    const unsigned d = (scenario_word & 0xFFU) % 10U;
    // Year value: up to 20 as it is, then 21..89 in steps of ten years, then 91..95 in steps of 50; 0 when lost.
    unsigned y = 0xFF;
    if (year <= 20) {
        y = year;
    } else {
        for (unsigned i = 1; i <= 0x45; ++i) {
            if ((i + 2) * 10 >= year) {
                y = i + 20;
                break;
            }
        }
        if (y == 0xFF) {
            for (unsigned i = 1; i <= 5; ++i) {
                if (710 + 50 * i >= year) {
                    y = i + 0x5A;
                    break;
                }
            }
        }
    }
    y &= 0xFFU;
    if (lost) {
        y = 0;
    }
    // Majority holdings: 0, 1, else 1 + count / 4 up to 9.
    unsigned c = majorities;
    if (majorities > 1) {
        c = 1;
        for (unsigned i = 1; i < 9; ++i) {
            if (4 * i <= majorities) {
                c = i + 1;
            }
        }
    }
    // Profit band: below 2,500,000 units 1, then steps of 3,750,000 up to 90, then 91..99 in steps of 70,000,000
    // from 1,420,000,000; above that 0. The US and floppy builds use 1,666,666 / 2,500,000 and 1,000,000 / 1,500,000.
    const sim::CurrencyRules& cur = sim::currency_rules(currency);
    unsigned p = 0xFF;
    if (profit < static_cast<std::uint32_t>(cur.end_code_first)) {
        p = 1;
    } else {
        for (unsigned i = 2; i <= 0x5A; ++i) {
            if (static_cast<std::uint64_t>(i) * static_cast<std::uint64_t>(cur.end_code_step) >= profit) {
                p = i;
                break;
            }
        }
        if (p == 0xFF) {
            for (unsigned i = 1; i <= 9; ++i) {
                if (static_cast<std::uint64_t>(i) * 70'000'000U + 1'350'000'000U >= profit) {
                    p = i + 0x5A;
                    break;
                }
            }
        }
    }
    if (p == 0xFF) {
        p = 0;
    }
    const unsigned check = (p + c + y + d) % 10U;
    std::uint32_t v = (p % 10U) * 10U + check;
    v = v * 10U + d;
    v = v * 10U + y / 10U;
    v = v * 10U + p / 10U;
    v = v * 10U + c;
    v = v * 10U + y % 10U;
    return static_cast<std::int32_t>(v * 7U + 30'000'003U);
}

}  // namespace oa4::app
