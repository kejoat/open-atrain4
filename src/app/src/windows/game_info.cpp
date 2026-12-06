// Spielinfo: System > Spielinfo (`info_window` 4a2b:0002, `info_subwindow` 4a2b:0c56; docs/spec/ui.md 8.1, 17).
//
// Window 5 (INFORMATION) offers GESAMTPLAN, LINIEN and FAHRPLAENE. A choice closes it and opens the page window 6 + k
// (560 x 316; 8 = 560 x 352 without the name bar) under the name bar 9 (STADT, BAHN-NAME); Esc or a right click on a
// page returns to window 5, Esc there leaves and the music goes back. The window plays music track 7 meanwhile
// (`music_play(7)`, restored with the previous number).
//
//  - Gesamtplan (6): the map view drawn off screen in bands and shrunk to 1/8 or 1/4 (4b7c:015e, ui.md 17.2).
//  - Linien (7): the satellite drawer with 4 x 2 cells, track and road colours on black land (3df6:0b4c).
//  - Fahrplaene (8): the schedule diagram of the chosen vehicle (3a59:02ea, transport.md 4.11), 14 rows, the row
//    scroll bar and the number grids (4a2b:0780, 0f94, 0860; ui.md 17.3).
//  - BMP-ABZUG: the whole page as the original's BMP (4ccc:0040, ui.md 17.4).
//
// All three pages are pixel-identical to the original's pictures in the Unicorn oracle (Berlin snapshot).
// The remake's additions sit under window 5: the "modified rules" marker and the PATCHES / SPIELREGELN buttons
// (not in a Classic run, which shows the original's window alone).
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "diagram_text.hpp"
#include "factories.hpp"
#include "month_chart.hpp"
#include "oa4/app/audio/sound_board.hpp"
#include "oa4/app/session.hpp"
#include "oa4/app/windows/bmp_export.hpp"
#include "oa4/app/windows/system_services.hpp"
#include "oa4/core/log.hpp"
#include "oa4/render/satellite.hpp"
#include "oa4/sim/transport/diagram.hpp"
#include "oa4/sim/transport/network.hpp"
#include "oa4/ui/input.hpp"
#include "system_widgets.hpp"

namespace oa4::app {
namespace {

constexpr std::uint32_t kMenuFmt = 5;
constexpr std::uint16_t kMenuEvent = 0xA4;  // System menu item (menu_window_position)
constexpr render::Size kMenuSize{144, 96};
// The pages sit at the fixed corner (32, 96) of the dialog area; centring a 576 x 288 box gives that corner at
// Classic and keeps the page in the same place of a wider dialog area.
constexpr render::Size kPageAnchor{576, 288};
constexpr std::int32_t kNameBarDy = 316;
constexpr std::uint32_t kNameBarFmt = 9;

// Hit ids of the menu window (the remake's strip below it continues the numbering).
constexpr std::uint16_t kHitOverview = 1000;
constexpr std::uint16_t kHitLines = 1001;
constexpr std::uint16_t kHitDiagram = 1002;
constexpr std::uint16_t kHitPatches = 1003;
constexpr std::uint16_t kHitTweaks = 1004;
// Vehicle number grid ids of the diagram page (ui.md 4.4, 9): 0x132 + train, 0x164 + bus.
constexpr std::uint16_t kHitTrainFirst = 0x132;
constexpr std::uint16_t kHitBusFirst = 0x164;
constexpr int kTrains = 30;
constexpr int kBuses = 20;

// The strip under window 5 (remake): marker box and two buttons, 144 x 76.
constexpr std::int32_t kStripId = 205;  // background-stack key (A4.FMT ids are < 100)
constexpr std::int32_t kStripH = 76;
constexpr render::Rect kMarkerBox{8, 8, 128, 16};
constexpr render::Rect kPatchesBox{8, 28, 128, 18};
constexpr render::Rect kTweaksBox{8, 50, 128, 18};

// Page layout, relative to the page window (Classic: window at (32, 96), screen = +32, +96; captures system/10..15).
constexpr std::int32_t kHatchX1 = 8, kHatchY1 = 40;
constexpr render::Rect kLinesView{24, 48, 512, 242};  // 56..567 x 144..385
constexpr render::Rect kBar{9, 297, 542, 10};         // 41..582 x 393..402, black frame, white thumb
constexpr std::uint8_t kBody = 0x0F;
constexpr std::uint8_t kHatchLine = 0x0B;
constexpr std::uint8_t kWhite = 0xBF;
constexpr std::uint8_t kBlack = 0x00;
constexpr std::uint8_t kInk = 0xBB;
constexpr std::uint8_t kYellow = 0xB7;
constexpr std::uint8_t kEndRow = 0x90;   // the first empty timetable row (2965:3918 turns 0x0F into it)
constexpr std::uint8_t kPassInk = 0xC1;  // "qq qq" of a stop the vehicle passes
constexpr std::uint8_t kNoSpeed = 0x08;  // speed class box of an empty slot (capture system/14: magenta)
constexpr std::uint8_t kBarFrame = 0x90;
constexpr std::uint8_t kNoBus =
    0x0D;  // bar in the bus grid's cells 21-30  // frame of the bars of the line map and the 1/8 overview
// The 1/4 thumb (4a2b:0574, 05d6): 284 wide, its centre x (Classic screen) from 183 (column 0) on; column =
// (centre - 183) * 100 / 431, at most 59. kHitThumbBar is the remake's hit id for a click on the bar.
constexpr std::int32_t kThumbW = 284;
constexpr std::int32_t kThumbHome = 183;
constexpr std::int32_t kThumbScale = 431;
constexpr std::int32_t kBarRight = 582;
constexpr int kOverviewMaxColumn = 59;
constexpr std::uint16_t kHitThumbBar = 0x7F1;
// Off-screen picture of the overview bands: rows from 480 like the original's video memory (Y = (y - vy - 1) * 8).
constexpr std::int32_t kOffscreenTop = 480;
constexpr std::int32_t kOffscreenRows = 480 + 176;

// Timetable (page 8): 14 rows of 19 px from y 69 (screen 165), columns of the capture `system/13`.
constexpr std::int32_t kRows = 14;
constexpr std::int32_t kRowY = 69;
constexpr std::int32_t kRowH = 19;
// Number grid of the vehicles (the widget's cells are 19 x 15 on a 20 x 16 pitch).
constexpr std::int32_t kGridX = 448;
constexpr std::int32_t kTrainTitleY = 48, kTrainCellsY = 70;
constexpr std::int32_t kBusTitleY = 172, kBusCellsY = 194;
constexpr std::int32_t kTitleW = 99, kTitleH = 20;

enum class Page : std::uint8_t { overview = 0, lines = 1, diagram = 2 };

std::string name_of(const std::array<std::uint8_t, 20>& field) {
    std::string text(field.begin(), field.end());
    if (const std::size_t nul = text.find('\0'); nul != std::string::npos) {
        text.resize(nul);
    }
    while (!text.empty() && text.back() == ' ') {
        text.pop_back();
    }
    return text;
}

std::string record_name(std::span<const std::uint8_t> bytes) {
    std::string text;
    for (const std::uint8_t b : bytes) {
        if (b == 0) {
            break;
        }
        text.push_back(static_cast<char>(b));
    }
    while (!text.empty() && text.back() == ' ') {
        text.pop_back();
    }
    return text;
}

class GameInfoWindow final : public GameWindow {
public:
    GameInfoWindow(const WindowEntry& entry, std::optional<Page> start) : entry_(&entry), start_(start) {}

    Step open(WindowContext& ctx) override {
        sys_ = ctx.system();
        if (audio::AudioService* sound = ctx.audio()) {
            sound->interrupt_music(audio::music::spielinfo);
            music_ = true;
        }
        menu_at_ = sys_ != nullptr ? sys_->menu_window_position(kMenuEvent, kMenuSize) : render::Point{240, 112};
        page_at_ = sys_ != nullptr ? sys_->menu_window_position(0, kPageAnchor) : render::Point{32, 96};
        if (sys_ != nullptr) {
            sys_->cover_system_menu();
        }
        try {
            if (start_) {
                open_page(ctx, *start_);  // registry entries 6..8 (--press, screenshots) start on their page
            } else {
                draw_menu(ctx);
            }
        } catch (const std::exception& e) {
            OA4_LOG_ERROR("app", "window '{}' (A4.FMT {}) cannot be drawn: {}", entry_->name, kMenuFmt, e.what());
            leave(ctx);
            return Step::close;
        }
        return Step::keep;
    }

    Step on_event(WindowContext& ctx, std::uint16_t code) override {
        try {
            return page_open_ ? on_page_event(ctx, code) : on_menu_event(ctx, code);
        } catch (const std::exception& e) {
            OA4_LOG_ERROR("app", "Spielinfo event {:#x} failed: {}", code, e.what());
            return Step::close;
        }
    }

    // The wheel scrolls the timetable of the diagram page like its up / down arrows (1001 / 1002).
    Step on_wheel(WindowContext& ctx, int notches, render::Point /*at*/) override {
        if (!page_open_ || page_ != Page::diagram) {
            return Step::keep;
        }
        for (int i = 0; i < std::abs(notches); ++i) {
            if (on_event(ctx, notches > 0 ? 1001 : 1002) == Step::close) {
                return Step::close;
            }
        }
        return Step::keep;
    }

    Step on_resume(WindowContext& ctx) override {
        // The BMP export (or its error banner) closed above us: the page is whole again.
        if (page_open_) {
            repaint(ctx);
        }
        return Step::keep;
    }

    void close(WindowContext& ctx) override {
        leave(ctx);
        close_fmt_windows(ctx);
        restore_strip(ctx);
    }

    [[nodiscard]] bool captures_escape() const noexcept override { return page_open_; }

private:
    // --- window 5 and the strip ---------------------------------------------------------------------------------

    void draw_menu(WindowContext& ctx) {
        ui::Desktop& desk = ctx.desktop();
        set_hit_offset(menu_at_);
        const ui::CursorPause pause(desk);
        desk.hover().clear(desk.canvas());
        draw_fmt(ctx, kMenuFmt, menu_at_);
        if (classic(ctx)) {
            page_open_ = false;  // Classic is the original's window alone: no marker, no PATCHES / SPIELREGELN (#92)
            return;
        }
        draw_strip(ctx);
        add_hit_table({ui::make_box(ui::kHitOffset, kHitPatches, kPatchesBox.x, kMenuSize.h + kPatchesBox.y,
                                    kPatchesBox.x + kPatchesBox.w - 1, kMenuSize.h + kPatchesBox.y + kPatchesBox.h - 1,
                                    ui::kFlagHoverGrey),
                       ui::make_box(ui::kHitOffset, kHitTweaks, kTweaksBox.x, kMenuSize.h + kTweaksBox.y,
                                    kTweaksBox.x + kTweaksBox.w - 1, kMenuSize.h + kTweaksBox.y + kTweaksBox.h - 1,
                                    ui::kFlagHoverGrey),
                       ui::HitEntry{}});
        page_open_ = false;
    }

    [[nodiscard]] static bool classic(WindowContext& ctx) {
        SystemServices* sys = ctx.system();
        return sys != nullptr && sys->settings().extras.classic_canvas;
    }

    void draw_strip(WindowContext& ctx) {
        ui::Desktop& desk = ctx.desktop();
        ui::Canvas& canvas = desk.canvas();
        const std::int32_t x = menu_at_.x;
        const std::int32_t y = menu_at_.y + kMenuSize.h;
        if (!strip_saved_) {
            desk.stack().save(canvas, kStripId, x, y, kMenuSize.w, kStripH);
            strip_saved_ = true;
        }
        canvas.box(x, y, x + kMenuSize.w - 1, y + kStripH - 1, kBody);
        canvas.outline(x, y, x + kMenuSize.w - 1, y + kStripH - 1, kInk);
        const ui::FmtFonts& fonts = desk.resources().fonts;
        if (fonts.asc16l == nullptr) {
            return;
        }
        const GameSession* session = ctx.session();
        const bool modified = session != nullptr && !session->rules().vanilla();
        const std::string marker = text(modified ? Text::modified_rules : Text::original_rules, ctx.language());
        centred_field(canvas, *fonts.asc16l, {x + kMarkerBox.x, y + kMarkerBox.y, kMarkerBox.w, kMarkerBox.h}, marker,
                      kWhite, modified ? kYellow : kHatchLine);
        centred_field(canvas, *fonts.asc16l, {x + kPatchesBox.x, y + kPatchesBox.y, kPatchesBox.w, kPatchesBox.h},
                      text(Text::bug_fixes, ctx.language()), kHatchLine, kHatchLine);
        centred_field(canvas, *fonts.asc16l, {x + kTweaksBox.x, y + kTweaksBox.y, kTweaksBox.w, kTweaksBox.h},
                      text(Text::gameplay_tweaks, ctx.language()), kHatchLine, kHatchLine);
    }

    static void centred_field(ui::Canvas& canvas, const formats::BitmapFont& font, const render::Rect& r,
                              const std::string& label, std::uint8_t fill, std::uint8_t border) {
        canvas.box(r.x, r.y, r.x + r.w - 1, r.y + r.h - 1, fill);
        canvas.outline(r.x, r.y, r.x + r.w - 1, r.y + r.h - 1, border);
        const std::int32_t width = 8 * static_cast<std::int32_t>(label.size());
        ui::draw_text16(canvas, font, label, r.x + std::max(1, (r.w - width) / 2), r.y + (r.h - 16) / 2 + 1, kInk);
    }

    void restore_strip(WindowContext& ctx) {
        if (strip_saved_) {
            ctx.desktop().stack().restore(ctx.desktop().canvas(), kStripId, menu_at_.x, menu_at_.y + kMenuSize.h);
            strip_saved_ = false;
        }
    }

    void leave(WindowContext& ctx) {
        if (music_) {
            if (audio::AudioService* sound = ctx.audio()) {
                sound->restore_music();
            }
            music_ = false;
        }
    }

    Step on_menu_event(WindowContext& ctx, std::uint16_t code) {
        switch (code) {
            case kHitOverview:
            case kHitLines:
            case kHitDiagram:
                open_page(ctx, static_cast<Page>(code - kHitOverview));
                return Step::keep;
            case kHitPatches:
                ctx.open_legacy(LegacyWindow::rules_fixes);
                return Step::close;
            case kHitTweaks:
                ctx.open_legacy(LegacyWindow::rules_tweaks);
                return Step::close;
            default:
                return Step::keep;
        }
    }

    // --- pages --------------------------------------------------------------------------------------------------

    void open_page(WindowContext& ctx, Page page) {
        OA4_LOG_SCOPE("GameInfoWindow::open_page", "page={} scale={} lines={} vehicle={}", static_cast<int>(page),
                      scale_, lines_buses_, vehicle_);
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        desk.hover().clear(desk.canvas());
        close_fmt_windows(ctx);  // window 5 goes; the strip stays until the whole window closes
        page_ = page;
        page_open_ = true;
        marked_scale_ = scale_;
        set_hit_offset(page_at_);
        draw_fmt(ctx, 6U + static_cast<std::uint32_t>(page), page_at_);
        if (page != Page::diagram) {
            draw_fmt(ctx, kNameBarFmt, {page_at_.x, page_at_.y + kNameBarDy});
            if (page == Page::overview) {
                add_hit_table({ui::make_box(ui::kHitOffset, kHitThumbBar, kBar.x, kBar.y, kBar.x + kBar.w - 1,
                                            kBar.y + kBar.h - 1),
                               ui::HitEntry{}});
            }
        } else {
            // 4a2b:0e5e: the chosen vehicle is part of the game (AV 0x131E); the list is traced again on every open.
            if (const GameSession* session = ctx.session(); session != nullptr) {
                vehicle_ = session->diagram_vehicle();
            }
            diagram_vehicle_ = -1;
            first_row_ = 0;
            add_grid_hits();
        }
        draw_page_content(ctx);
    }

    void back_to_menu(WindowContext& ctx) {
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        desk.hover().clear(desk.canvas());
        close_fmt_windows(ctx);
        page_open_ = false;
        draw_menu(ctx);
    }

    Step on_page_event(WindowContext& ctx, std::uint16_t code) {
        if (code == ui::event::escape) {
            back_to_menu(ctx);
            return Step::keep;
        }
        bool changed = false;
        switch (page_) {
            case Page::overview:
                if (code == 1002) {
                    export_bmp(ctx);
                } else {
                    changed = overview_event(ctx, code);
                }
                break;
            case Page::lines:
                if (code == 1000 || code == 1001) {
                    changed = lines_buses_ != (code == 1001);
                    lines_buses_ = code == 1001;
                } else if (code == 1002) {
                    export_bmp(ctx);
                }
                break;
            case Page::diagram:
                if (code == 1000) {
                    export_bmp(ctx);
                } else if (code == 1001 || code == 1002) {
                    const int next =
                        std::clamp(first_row_ + (code == 1001 ? -1 : 1), 0, std::max(0, rows_count(ctx) - kRows));
                    changed = next != first_row_;
                    first_row_ = next;
                } else if (code >= kHitTrainFirst && code < kHitTrainFirst + kTrains) {
                    changed = choose_vehicle(ctx, code - kHitTrainFirst);
                } else if (code >= kHitBusFirst && code < kHitBusFirst + kBuses) {
                    changed = choose_vehicle(ctx, kTrains + (code - kHitBusFirst));
                }
                break;
        }
        if (changed) {
            repaint(ctx);
        }
        return Step::keep;
    }

    // 4a2b:0b04: a grid click on another vehicle stores it in the game state (DS:0xA28E, 4a2b:0bc5 / 0bf9) and
    // starts its list at the first row.
    bool choose_vehicle(WindowContext& ctx, int slot) {
        if (slot == vehicle_) {
            return false;
        }
        vehicle_ = slot;
        first_row_ = 0;
        if (GameSession* session = ctx.session(); session != nullptr) {
            session->set_diagram_vehicle(slot);
        }
        return true;
    }

    // 1/8, 1/4 and the thumb of the 1/4 map (4a2b:063c drags it with the mouse; the remake also steps it with the
    // scroll keys, one map column each).
    bool overview_event(WindowContext& ctx, std::uint16_t code) {
        const int before_scale = scale_;
        const std::int32_t before = thumb_x_;
        if (code == 1000) {
            scale_ = 8;
        } else if (code == 1001) {
            scale_ = 4;
        } else if (code == kHitThumbBar && scale_ == 4) {
            thumb_x_ = ctx.desktop().input().position().x - page_at_.x + 32;
        } else if (code == ui::event::scroll_left || code == ui::event::scroll_right) {
            const int col =
                std::clamp(overview_column() + (code == ui::event::scroll_left ? -1 : 1), 0, kOverviewMaxColumn);
            thumb_x_ = kThumbHome + (col * kThumbScale + 99) / 100;
        }
        thumb_x_ = std::clamp(thumb_x_, kThumbHome, kBarRight - kThumbW / 2);
        return scale_ != before_scale || thumb_x_ != before;
    }

    // 4a2b:05d6: the first map column of the 1/4 map from the thumb centre (screen x at Classic), 0..59.
    [[nodiscard]] int overview_column() const {
        return std::clamp((thumb_x_ - kThumbHome) * 100 / kThumbScale, 0, kOverviewMaxColumn);
    }

    void add_grid_hits() {
        ui::HitTable table;
        for (int n = 0; n < kTrains; ++n) {
            const render::Rect c = grid_cell(kGridX, kTrainCellsY, n);
            table.push_back(ui::make_box(ui::kHitOffset, kHitTrainFirst + n, c.x, c.y, c.x + c.w - 1, c.y + c.h - 1,
                                         ui::kFlagHoverGrey));
        }
        for (int n = 0; n < kBuses; ++n) {
            const render::Rect c = grid_cell(kGridX, kBusCellsY, n);
            table.push_back(ui::make_box(ui::kHitOffset, kHitBusFirst + n, c.x, c.y, c.x + c.w - 1, c.y + c.h - 1,
                                         ui::kFlagHoverGrey));
        }
        table.emplace_back();
        add_hit_table(std::move(table));
    }

    static render::Rect grid_cell(std::int32_t x, std::int32_t y, int n) {
        return {x + 20 * (n % 5), y + 16 * (n / 5), 19, 15};
    }

    // --- drawing ------------------------------------------------------------------------------------------------

    // The page window drawn again in place (a changed choice or the area under a closed child).
    void repaint(WindowContext& ctx) {
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        desk.hover().clear(desk.canvas());
        desk.fmt().draw(desk.canvas(), 6U + static_cast<std::uint32_t>(page_), page_at_.x, page_at_.y,
                        sysui::window_options(ctx));
        draw_page_content(ctx);
    }

    void draw_page_content(WindowContext& ctx) {
        ui::Desktop& desk = ctx.desktop();
        const GameSession* session = ctx.session();
        const std::uint32_t id = 6U + static_cast<std::uint32_t>(page_);
        if (const formats::A4Fmt* fmt = desk.resources().fmt; fmt != nullptr && fmt->windows().size() > id) {
            const formats::FmtWindow& window = fmt->window(id);
            switch (page_) {
                case Page::overview:
                    // The green mark shows the scale the page opened with: a click on 1/8 or 1/4 redraws the map
                    // but not the mark (verified in the original, headless capture 2026-12-06).
                    sysui::paint_chosen(desk.canvas(), desk.resources().fonts, window, page_at_,
                                        marked_scale_ == 8 ? 0U : 1U);
                    break;
                case Page::lines:
                    sysui::paint_chosen(desk.canvas(), desk.resources().fonts, window, page_at_,
                                        lines_buses_ ? 1U : 0U);
                    break;
                case Page::diagram:
                    break;
            }
        }
        if (page_ == Page::diagram) {
            draw_diagram(ctx, session);
        } else {
            draw_hatch(desk.canvas());
            if (page_ == Page::overview) {
                draw_overview(ctx, session);
            } else {
                draw_lines(ctx, session);
            }
            draw_name_bar(ctx, session);
        }
    }

    // 4b7c:067e: the hatch 544 x 256 at (8, 40) of the page (4 x 4 grid of 0x0B on 0x0F, 4b7c:0774), then the frames
    // of the picture (8, 40)-(551, 296) and of the bar (8, 296)-(551, 307) in 0x0B.
    void draw_hatch(ui::Canvas& canvas) const {
        const std::int32_t x = page_at_.x + kHatchX1;
        const std::int32_t y = page_at_.y + kHatchY1;
        canvas.box(x, y, x + 543, y + 255, kBody);
        for (std::int32_t i = 0; i < 544; i += 4) {
            canvas.line(x + i, y, x + i, y + 255, kHatchLine);
        }
        for (std::int32_t j = 0; j < 256; j += 4) {
            canvas.line(x, y + j, x + 543, y + j, kHatchLine);
        }
        canvas.outline(x, y, x + 543, y + 256, kHatchLine);
        canvas.outline(x, y + 256, x + 543, y + 267, kHatchLine);
    }

    // Scroll bar: black frame, white thumb as long as the share of the canvas that is visible.
    void draw_bar(ui::Canvas& canvas, std::int32_t visible, std::int32_t total, std::int32_t offset) const {
        const std::int32_t x = page_at_.x + kBar.x;
        const std::int32_t y = page_at_.y + kBar.y;
        const std::int32_t track = kBar.w;
        const std::int32_t thumb = total <= visible ? track : std::max(8, track * visible / total);
        const std::int32_t free = track - thumb;
        const std::int32_t left = total <= visible ? 0 : free * offset / std::max(1, total - visible);
        canvas.box(x, y, x + track - 1, y + kBar.h - 1, kBody);
        canvas.outline(x + left, y, x + left + thumb - 1, y + kBar.h - 1, kBlack);
        canvas.box(x + left + 1, y + 1, x + left + thumb - 2, y + kBar.h - 2, kWhite);
    }

    // The bar of the line map and the 1/8 overview (4a2b:0c56, 03d2): white with a 0x90 frame.
    void draw_full_bar(ui::Canvas& canvas) const {
        const std::int32_t x = page_at_.x + kBar.x;
        const std::int32_t y = page_at_.y + kBar.y;
        canvas.box(x, y, x + kBar.w - 1, y + kBar.h - 1, kWhite);
        canvas.outline(x, y, x + kBar.w - 1, y + kBar.h - 1, kBarFrame);
    }

    // 4b7c:015e: the overview is the map view itself, drawn band by band off screen (window 0 with its origin (32, 16),
    // deepest level 15, no mesh; the original uses the video memory below row 480) and shrunk by taking every fourth
    // pixel of every fourth row (4b7c:092a / 0a5c / 0b30). 1/8: half size, 8 x 6 bands of 16 columns x 22 rows (256 x
    // 88 pixels from x 32) to 64 x 22 at (64 + 64 k, 204 + 22 j), clip (64, 204) 496 x 116. 1/4: full size, 4 x 6 bands
    // of 20 columns x 22 rows (640 x 176) to 160 x 44 at (48 + 160 k, 144 + 44 j), clip (48, 146) 528 x 236, from the
    // thumb's column; the last band redraws only what is left of the 66 (126) columns.
    void draw_overview(WindowContext& ctx, const GameSession* session) {
        ui::Canvas& canvas = ctx.desktop().canvas();
        if (scale_ == 8) {
            draw_full_bar(canvas);
        } else {
            // 03d2 / 0574: the bar 0x0F with the thumb (284 wide) centred at thumb_x_, kept inside the bar.
            const std::int32_t bx = page_at_.x + kBar.x;
            const std::int32_t by = page_at_.y + kBar.y;
            canvas.box(bx, by, bx + kBar.w - 1, by + kBar.h - 1, kBody);
            const std::int32_t left = std::clamp(thumb_x_ - kThumbW / 2 - 32, kBar.x, kBar.x + kBar.w - kThumbW);
            canvas.box(page_at_.x + left, by, page_at_.x + left + kThumbW - 1, by + kBar.h - 1, kWhite);
            canvas.outline(page_at_.x + left, by, page_at_.x + left + kThumbW - 1, by + kBar.h - 1, kBarFrame);
        }
        if (session == nullptr) {
            return;
        }
        const bool eighth = scale_ == 8;
        const int columns = eighth ? 126 : 66;
        const int band_cols = eighth ? 16 : 20;
        const int zoom = eighth ? 2 : 1;
        const std::int32_t src_x = eighth ? 32 : 0;
        const std::int32_t src_w = eighth ? 256 : 640;
        const std::int32_t src_h = eighth ? 88 : 176;
        const std::int32_t col_px = 32 / zoom;  // a cell column in the off-screen picture
        const render::Rect clip = eighth ? render::Rect{32, 108, 496, 116} : render::Rect{16, 50, 528, 236};
        const render::Point dest0 = eighth ? render::Point{32, 108} : render::Point{16, 48};
        const int first_col = eighth ? 0 : overview_column();
        render::Framebuffer8 work({640, kOffscreenRows}, 0);
        render::MapViewState state;
        state.mesh = 0;  // 4b7c:0400 clears DS:0x0EE2 while it draws
        for (int k = 0; k * band_cols < columns; ++k) {
            const int cols = std::min(band_cols, columns - k * band_cols);
            for (int j = 0; j < 6; ++j) {
                render::MapViewport view;
                view.cell_x = first_col + 1 + k * band_cols;
                view.cell_y = -(kOffscreenTop / (8 / zoom)) + 1 + 22 * j;
                view.origin = {32, 16};  // window 0 keeps its origin; 4b7c:0400 clears only the pixel scroll
                view.redraw = {src_x, kOffscreenTop, cols * col_px, src_h};
                view.zoom = zoom;
                view.deepest_level = 15;
                if (!ctx.render_map(work, view, state)) {
                    return;
                }
                const std::int32_t dx = page_at_.x + dest0.x + (src_w / 4) * k;
                const std::int32_t dy = page_at_.y + dest0.y + (src_h / 4) * j;
                for (std::int32_t r = 0; r < src_h / 4; ++r) {
                    for (std::int32_t c = 0; c < src_w / 4; ++c) {
                        const std::int32_t x = dx + c;
                        const std::int32_t y = dy + r;
                        if (x < page_at_.x + clip.x || x >= page_at_.x + clip.x + clip.w || y < page_at_.y + clip.y ||
                            y >= page_at_.y + clip.y + clip.h) {
                            continue;
                        }
                        canvas.pixel(x, y, work.at({src_x + 4 * c, kOffscreenTop + 4 * r}));
                    }
                }
            }
        }
    }

    // 3df6:0b4c with the large cells of Spielinfo (DS:0x1EB6 = 1): map rows 6..126, four columns per group; every cell
    // is 4 x 2 pixels (3df6:0c74), odd rows start 2 pixels to the right and show the colour carried from the last
    // group of the previous odd row there (initially 0, never reset within a picture).
    void draw_lines(WindowContext& ctx, const GameSession* session) {
        ui::Canvas& canvas = ctx.desktop().canvas();
        draw_full_bar(canvas);
        const world::GameTables* tables = ctx.game_tables();
        if (session == nullptr || tables == nullptr) {
            return;
        }
        try {
            const render::SatelliteMap sat(tables->satellite);
            const world::MapData map = session->map_data();
            const std::int32_t ox = page_at_.x + kLinesView.x;
            const std::int32_t oy = page_at_.y + kLinesView.y;
            std::uint8_t carried = 0;
            std::array<std::uint8_t, 16> px{};
            for (int r = render::kSatelliteFirstRow; r < render::kSatelliteRowEnd; ++r) {
                const bool odd = (r & 1) != 0;
                for (int g = 0; g < world::kMapSize; g += 4) {
                    std::array<std::uint8_t, 4> c{};
                    for (std::size_t i = 0; i < 4; ++i) {
                        c[i] = sat.route_colour(map, g + static_cast<int>(i), r, lines_buses_);
                    }
                    for (std::size_t i = 0; i < 16; ++i) {
                        // Even rows: c0 c0 c0 c0 c1 ...; odd rows: two pixels of the carried colour first.
                        const std::size_t k = odd ? (i + 2) / 4 : i / 4 + 1;
                        px[i] = k == 0 ? carried : c[k - 1];
                    }
                    if (odd) {
                        carried = c[3];
                    }
                    const std::int32_t x = ox + 4 * g;
                    const std::int32_t y = oy + 2 * (r - render::kSatelliteFirstRow);
                    for (std::int32_t dy = 0; dy < 2; ++dy) {
                        for (std::size_t i = 0; i < px.size(); ++i) {
                            canvas.pixel(x + static_cast<std::int32_t>(i), y + dy, px[i]);
                        }
                    }
                }
            }
        } catch (const std::exception& e) {
            OA4_LOG_WARN("app", "Spielinfo line map not drawn: {}", e.what());
        }
    }
    void draw_name_bar(WindowContext& ctx, const GameSession* session) const {
        if (session == nullptr) {
            return;
        }
        ui::Desktop& desk = ctx.desktop();
        const ui::FmtFonts& fonts = desk.resources().fonts;
        if (fonts.asc16l == nullptr) {
            return;
        }
        // 4a2b:0c56: city (18 characters) at (150, 424) and company (16) at (441, 424), glyphs from y + 2.
        const std::int32_t y = page_at_.y + kNameBarDy + 14;
        ui::draw_text16(desk.canvas(), *fonts.asc16l, name_of(session->state().city_name).substr(0, 18),
                        page_at_.x + 118, y, kInk);
        ui::draw_text16(desk.canvas(), *fonts.asc16l, name_of(session->state().company_name).substr(0, 16),
                        page_at_.x + 409, y, kInk);
    }

    // --- timetable (4a2b:0780, 0860, 0f94; ui.md 17.3) ------------------------------------------------------------

    // The diagram of the chosen vehicle (3a59:02ea), computed when the page opens or the vehicle changes. An empty
    // slot (error 6) leaves the rows of the vehicle before (5c31:DDBE is not cleared): they are drawn as empty rows
    // but still size the scroll bar (quirk).
    const sim::transport::Diagram& diagram(WindowContext& ctx) {
        if (!diagram_ || diagram_vehicle_ != vehicle_) {
            diagram_vehicle_ = vehicle_;
            const GameSession* session = ctx.session();
            const sim::transport::Network* net = session != nullptr ? session->network() : nullptr;
            sim::transport::Diagram fresh;
            if (net != nullptr) {
                fresh = sim::transport::schedule_diagram(*net, session->state().hour, session->state().sub_tick,
                                                         static_cast<unsigned>(vehicle_));
            }
            if (fresh.error == 6 && diagram_) {
                fresh.rows = std::move(diagram_->rows);
            }
            diagram_ = std::move(fresh);
        }
        return *diagram_;
    }

    // Rows the scroll bar offers: the list, at least 14 (4a2b:0ab2).
    int rows_count(WindowContext& ctx) { return std::max(kRows, static_cast<int>(diagram(ctx).rows.size())); }

    static void hatch(ui::Canvas& canvas, const render::Rect& r, std::int32_t step_x, std::int32_t step_y,
                      std::uint8_t fill, std::uint8_t line) {
        // 4b7c:0774: a filled box, then lines every step_x / step_y pixels from its corner.
        canvas.box(r.x, r.y, r.x + r.w - 1, r.y + r.h - 1, fill);
        for (std::int32_t i = 0; i < r.w; i += step_x) {
            canvas.line(r.x + i, r.y, r.x + i, r.y + r.h - 1, line);
        }
        for (std::int32_t j = 0; j < r.h; j += step_y) {
            canvas.line(r.x, r.y + j, r.x + r.w - 1, r.y + j, line);
        }
    }

    // 2965:3918: `from` becomes `to` inside the rectangle (inclusive).
    static void swap_colour(ui::Canvas& canvas, std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2,
                            std::uint8_t from, std::uint8_t to) {
        render::Framebuffer8& fb = canvas.framebuffer();
        for (std::int32_t y = std::max(0, y1); y <= std::min(y2, fb.height() - 1); ++y) {
            for (std::int32_t x = std::max(0, x1); x <= std::min(x2, fb.width() - 1); ++x) {
                if (fb.at({x, y}) == from) {
                    fb.put({x, y}, to);
                }
            }
        }
    }

    // Inverse cells of 28ad:000a / 08a2 / 0150: black glyphs on the box colour (grey by default), 14 rows.
    static void cells(ui::Canvas& canvas, const formats::BitmapFont& font, std::string_view text, std::int32_t x,
                      std::int32_t y, std::uint8_t box = kBody) {
        for (const char ch : text) {
            canvas.glyph_inverse(font, static_cast<std::uint8_t>(ch), x, y, box, 14, kBlack);
            x += 8;
        }
    }

    void draw_diagram(WindowContext& ctx, const GameSession* session) {
        ui::Desktop& desk = ctx.desktop();
        ui::Canvas& canvas = desk.canvas();
        const ui::FmtFonts& fonts = desk.resources().fonts;
        if (fonts.asc16l == nullptr) {
            return;
        }
        const formats::BitmapFont& big = *fonts.asc16l;
        const std::int32_t ox = page_at_.x;
        const std::int32_t oy = page_at_.y;
        const bool bus = vehicle_ >= kTrains;
        const sim::transport::Network* net = session != nullptr ? session->network() : nullptr;
        const sim::transport::Vehicle* vehicle =
            net != nullptr ? &net->vehicles[static_cast<std::size_t>(vehicle_)] : nullptr;
        const VehicleTexts& texts = ctx.vehicle_texts();

        // 4a2b:0860, the header: column title, ZUGTYP (model name, speed class), the vehicle's name centred.
        canvas.box(ox + 40, oy + 50, ox + 160, oy + 64, kWhite);
        const std::string& title = texts.stop_title[bus ? 1 : 0];
        ui::draw_text16(canvas, big, title.empty() ? (bus ? "HALTESTELLE" : "BAHNHOF") : title, ox + 40, oy + 50 + 2,
                        kInk);
        const unsigned model = vehicle != nullptr ? vehicle->model : 0U;
        const std::string type =
            diagram_text::model_type(model < texts.model_name.size() ? texts.model_name[model] : std::string{});
        cells(canvas, big, type, ox + 326, oy + 16);
        if (model != 0) {
            const int cls = vehicle->speed_delay == 0 ? 0 : (vehicle->speed_delay == 1 ? 1 : 2);
            cells(canvas, big, texts.speed_name[static_cast<std::size_t>(cls)], ox + 392, oy + 16);
        } else {
            cells(canvas, big, "     -", ox + 392, oy + 16, kNoSpeed);  // empty slot (capture system/14)
        }
        canvas.box(ox + 195, oy + 49, ox + 433, oy + 66, kWhite);
        if (vehicle != nullptr && model != 0) {
            const std::string name = record_name(vehicle->name).substr(0, 20);
            ui::draw_text16(canvas, big, name, ox + diagram_text::name_x(name.size()), oy + 50 + 2, kInk);
        }

        // 4a2b:0780: the five column blocks of the table (DS:0x533E, 16 bytes each), then 14 rows from the first.
        struct Block {
            render::Rect r;
            std::int32_t step_x;
            std::uint8_t fill;
        };
        static constexpr std::array<Block, 5> kBlocks{{{{32, 69, 161, 267}, 160, kBody},
                                                       {{194, 69, 55, 267}, 55, kBody},
                                                       {{248, 69, 19, 267}, 19, kYellow},
                                                       {{266, 69, 81, 267}, 81, kBody},
                                                       {{346, 69, 89, 267}, 88, kBody}}};
        for (const Block& b : kBlocks) {
            hatch(canvas, {ox + b.r.x, oy + b.r.y, b.r.w, b.r.h}, b.step_x, kRowH, b.fill, kHatchLine);
        }
        const sim::transport::Diagram& d = diagram(ctx);
        bool end_drawn = model == 0;  // DS:0xA282: the first empty row after the list is black
        for (int row = 0; row < kRows; ++row) {
            const int index = first_row_ + row;
            const std::int32_t y = oy + kRowY + row * kRowH;
            if (index < static_cast<int>(d.rows.size()) && model != 0) {
                draw_stop_row(canvas, fonts, *net, d.rows[static_cast<std::size_t>(index)], bus, ox, y);
            } else {
                std::uint8_t ink = kHatchLine;
                if (!end_drawn) {
                    swap_colour(canvas, ox + 32, y, ox + 192, y + kRowH, kBody, kEndRow);
                    swap_colour(canvas, ox + 194, y, ox + 248, y + kRowH, kBody, kEndRow);
                    swap_colour(canvas, ox + 266, y, ox + 434, y + kRowH, kBody, kEndRow);
                    end_drawn = true;
                    ink = kWhite;
                }
                ui::draw_text16(canvas, big, "----------------", ox + 52, y + 3, ink);
                ui::draw_text16(canvas, big, "-", ox + 204, y + 3, ink);
                ui::draw_text16(canvas, big, "--:--", ox + 276, y + 3, ink);
                ui::draw_text16(canvas, big, "--:--", ox + 352, y + 3, ink);
            }
        }
        draw_row_bar(canvas, static_cast<int>(std::max<std::size_t>(d.rows.size(), kRows)));
        draw_vehicle_grid(canvas, big, ctx, net, ox, oy);
    }

    // 337a:000e(44, 164, rows, 14, series 13, first) drawn by 337a:02fa: track x 44..56, y 165..411 with the grid of
    // series 13, a white thumb framed 0x90 as long as 14 of the rows.
    void draw_row_bar(ui::Canvas& canvas, int count) const {
        const std::int32_t x1 = page_at_.x + 12;
        const std::int32_t y1 = page_at_.y + kRowY;
        const std::int32_t x2 = x1 + 4 * 3;
        const std::int32_t y2 = y1 + 4 * 62 - 2;
        const std::int32_t thumb = (y2 - y1) * kRows / count;
        canvas.box(x1, y1 - 1, x2, y2, kBody);
        chart::draw_grid(canvas, x1, y1 - 1, 13);
        canvas.line(x1, y1 - 1, x2, y1 - 1, kHatchLine);
        canvas.line(x1, y2 + 1, x2, y2 + 1, kHatchLine);
        const std::int32_t t = count - first_row_ == kRows ? y2 - thumb : ((y2 - y1) * first_row_ / count) + y1;
        canvas.box(x1, t, x2, t + thumb, kWhite);
        canvas.outline(x1, t, x2, t + thumb, kBarFrame);
    }

    // 4a2b:0f94 for a list row: name, platform, the arrow of the row kind, arrival, stop length or departure.
    void draw_stop_row(ui::Canvas& canvas, const ui::FmtFonts& fonts, const sim::transport::Network& net,
                       const sim::transport::DiagramRow& r, bool bus, std::int32_t ox, std::int32_t y) const {
        const formats::BitmapFont& big = *fonts.asc16l;
        const sim::transport::StopTable& table = bus ? net.bus_stops : net.stations;
        const auto st = static_cast<std::size_t>(r.station);
        const std::string name =
            st < table.count() ? record_name(table.raw().subspan(st * table.stride() + 0x10, 16)) : std::string{};
        ui::draw_text16(canvas, big, name, ox + 52, y + 3 + 2, kInk);
        const auto small = [&](std::string_view s, std::int32_t x) {
            if (fonts.asc08s != nullptr) {
                ui::draw_text8(canvas, *fonts.asc08s, s, x, y + 11, kInk);
            }
        };
        if (r.flags == 0) {
            // Passes through: one arrow glyph and the dotted times.
            canvas.glyph_transparent(big, 0x71, ox + 254, y + 2, kInk, big.cell_height());
            ui::draw_text16(canvas, big, "qq qq", ox + 276, y + 2, kPassInk);
            ui::draw_text16(canvas, big, "qq qq", ox + 356, y + 2, kPassInk);
            return;
        }
        if (vehicle_ < kTrains - 1) {  // 0xA28E < 29: the last train slot shows no platform (original)
            cells(canvas, big, std::to_string(r.platform + 1), ox + 204, y + 3);
            small("RANG.", ox + 216);
        } else {
            ui::draw_text16(canvas, big, "-", ox + 204, y + 3, kHatchLine);
        }
        // The arrow: glyph pair 2c + 94 / 2c + 95 with c = 1 (fixed time), 2 (one hour), 3 (turn), 4 (first).
        const int c = diagram_text::arrow_kind(r.flags);
        canvas.glyph_transparent(big, static_cast<std::uint8_t>(0x20 + 2 * c + 94), ox + 249, y + 2, kInk,
                                 big.cell_height());
        canvas.glyph_transparent(big, static_cast<std::uint8_t>(0x20 + 2 * c + 95), ox + 257, y + 2, kInk,
                                 big.cell_height());
        if (r.flags < sim::transport::kDiagramFirst) {
            cells(canvas, big, diagram_text::hour_cells(r.arrive), ox + 276, y + 3);
        } else {
            ui::draw_text16(canvas, big, "--:--", ox + 276, y + 3, kHatchLine);
        }
        small("AN", ox + 320);
        if ((r.flags & sim::transport::kDiagramOneHour) != 0) {
            cells(canvas, big, "1ST", ox + 356, y + 5);
            small("ABFH.", ox + 400);
        } else {
            cells(canvas, big, diagram_text::hour_cells(r.depart), ox + 356, y + 3);
        }
    }

    // The number grids of the diagram (window 8; the cells as the right panel's 1822:1ada): 19 x 15 cells of 0x0B on a
    // 20 x 16 pitch, the number in ASC08L (0xBB on the map, 0x0F off it), the model colour underlined in rows 12-14,
    // the chosen cell marked green (1822:1362); the bus grid's cells 21-30 hold a red bar.
    void draw_vehicle_grid(ui::Canvas& canvas, const formats::BitmapFont& big, WindowContext& ctx,
                           const sim::transport::Network* net, std::int32_t ox, std::int32_t oy) const {
        const bool de = ctx.language() == Language::de;
        auto title = [&](std::int32_t y, const std::string& label) {
            const std::int32_t x = ox + kGridX;
            canvas.box(x, oy + y, x + kTitleW - 1, oy + y + kTitleH - 1, kWhite);
            canvas.outline(x, oy + y, x + kTitleW - 1, oy + y + kTitleH - 1, kHatchLine);
            const std::int32_t width = 8 * static_cast<std::int32_t>(label.size());
            // The titles end at x + 63 (measured for ZÜGE and BUSSE in the oracle's picture).
            ui::draw_text16(canvas, big, label, x + 64 - width, oy + y + 4, kInk);
        };
        title(kTrainTitleY, de ? "ZhGE" : "TRAINS");
        title(kBusTitleY, de ? "BUSSE" : "BUSES");
        const formats::BitmapFont* digits = ctx.desktop().resources().fonts.asc08l;
        const VehicleTexts& texts = ctx.vehicle_texts();
        for (int cell = 0; cell < 2 * kTrains; ++cell) {
            const bool bus = cell >= kTrains;
            const int n = bus ? cell - kTrains : cell;
            const render::Rect c = grid_cell(ox + kGridX, oy + (bus ? kBusCellsY : kTrainCellsY), n);
            canvas.box(c.x, c.y, c.x + c.w - 1, c.y + c.h - 1, kHatchLine);
            if (bus && n >= kBuses) {
                canvas.line(c.x + 6, c.y + 6, c.x + 13, c.y + 6, kNoBus);
                continue;
            }
            const int slot = bus ? kTrains + n : n;
            const sim::transport::Vehicle* v =
                net != nullptr ? &net->vehicles[static_cast<std::size_t>(slot)] : nullptr;
            const int number = n + 1;
            if (digits != nullptr) {
                const std::uint8_t colour = v != nullptr && v->on_map() ? kInk : kBody;
                if (number < 10) {
                    canvas.glyph_transparent(*digits, static_cast<std::uint8_t>('0' + number), c.x + 6, c.y + 3, colour,
                                             8);
                } else {
                    canvas.glyph_transparent(*digits, static_cast<std::uint8_t>('0' + number / 10), c.x + 1, c.y + 3,
                                             colour, 8);
                    const std::int32_t units_x = c.x + ((number < 20 && number != 11) ? 9 : 10);
                    canvas.glyph_transparent(*digits, static_cast<std::uint8_t>('0' + number % 10), units_x, c.y + 3,
                                             colour, 8);
                }
            }
            if (v != nullptr && v->model != 0 && v->model < texts.model_colour.size()) {
                for (std::int32_t dy = 12; dy <= 14; ++dy) {
                    canvas.line(c.x, c.y + dy, c.x + c.w - 1, c.y + dy, texts.model_colour[v->model]);
                }
            }
            if (slot == vehicle_) {
                // 1822:1362: the cell colour and the on-map text colour change to the chosen ones.
                render::Framebuffer8& fb = canvas.framebuffer();
                for (std::int32_t y = c.y; y < c.y + c.h; ++y) {
                    for (std::int32_t x = c.x; x < c.x + c.w; ++x) {
                        const std::uint8_t p = fb.at({x, y});
                        if (p == kHatchLine) {
                            fb.put({x, y}, sysui::kChosenFill);
                        } else if (p == kInk) {
                            fb.put({x, y}, kWhite);
                        }
                    }
                }
            }
        }
    }

    // --- BMP-ABZUG ----------------------------------------------------------------------------------------------

    // 4ccc:0324(window 29 at (440, 16), the rectangle (32, 96) 560 x 352): the whole page with the name bar, in the
    // screen palette, as <name>.BMP (4ccc:0040).
    void export_bmp(WindowContext& ctx) {
        const render::Rect area{page_at_.x, page_at_.y, 560, 352};
        ui::Desktop& desk = ctx.desktop();
        const std::filesystem::path dir = ctx.export_dir();
        const formats::Palette* screen = ctx.screen_palette();
        const formats::Palette palette = screen != nullptr ? *screen : formats::greyscale_palette();
        if (screen == nullptr) {
            OA4_LOG_WARN("app", "BMP export: no screen palette, the file gets a grey ramp");
        }
        request_bmp_export({.name = "A4",
                            .write =
                                [&desk, area, dir, palette](const std::string& name) {
                                    return write_bmp(dir / (bmp_file_stem(name) + ".BMP"), desk.canvas().framebuffer(),
                                                     area, palette);
                                },
                            .at = render::Point{page_at_.x + 408, page_at_.y - 80}});
        ctx.open_window("bmp_export");
    }

    const WindowEntry* entry_;
    std::optional<Page> start_;
    SystemServices* sys_ = nullptr;
    render::Point menu_at_{};
    render::Point page_at_{};
    bool page_open_ = false;
    bool strip_saved_ = false;
    bool music_ = false;
    Page page_ = Page::overview;
    int scale_ = 4;                                   // MASSSTAB: 8 = 1/8, 4 = 1/4 (the capture's default is 1/4)
    int marked_scale_ = 4;                            // the scale marked green: scale_ when the page opened
    bool lines_buses_ = false;                        // ZUEGE / BUSSE of the line map
    int vehicle_ = 0;                                 // chosen vehicle (DS:0xA28E): 0..29 trains, 30..49 buses
    int first_row_ = 0;                               // first visible timetable row (DS:0x0320)
    std::optional<sim::transport::Diagram> diagram_;  // rows of diagram_vehicle_ (5c31:DDBE)
    int diagram_vehicle_ = -1;
    std::int32_t thumb_x_ = kThumbHome;  // DS:0x1EA6, centre of the 1/4 thumb
};

}  // namespace

namespace factory {

std::unique_ptr<GameWindow> game_info(const WindowEntry& entry) {
    std::optional<Page> start;
    if (entry.fmt_id >= 6 && entry.fmt_id <= 8) {
        start = static_cast<Page>(entry.fmt_id - 6);
    }
    return std::make_unique<GameInfoWindow>(entry, start);
}

}  // namespace factory
}  // namespace oa4::app
