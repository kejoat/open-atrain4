// Spielinfo: System > Spielinfo (`info_window` 4a2b:0002, `info_subwindow` 4a2b:0c56; docs/spec/ui.md 8.1, 17).
//
// Window 5 (INFORMATION) offers GESAMTPLAN, LINIEN and FAHRPLAENE. A choice closes it and opens the page window 6 + k
// (560 x 316; 8 = 560 x 352 without the name bar) under the name bar 9 (STADT, BAHN-NAME); Esc or a right click on a
// page returns to window 5, Esc there leaves and the music goes back. The window plays music track 7 meanwhile
// (`music_play(7)`, restored with the previous number).
//
//  - Gesamtplan (6): the overview map at 1/8 or 1/4 (MASSSTAB), scrollable at 1/4.
//  - Linien (7): the map at 1/8 on black with the water, the track cells and the stops each train / bus calls at,
//    ZUEGE / BUSSE and BMP-ABZUG.
//  - Fahrplaene (8): the timetable (KURSBUCH) of the chosen vehicle, 14 rows, with the number grid of the vehicles.
//
// Pixel-checked against the captures `system/10..15` (frames, hatch, bars, grids, captions, button marks). The map
// content is the remake's reading of what the original draws (the drawing routines 4b7c:0008 / 067e / 0774 are not
// traced): terrain colours from the satellite table, the plan view at 1/8 and 1/4 of the 32 x 16 cell, the lines
// as polylines through the stops of a vehicle; the timetable rows follow the station nibbles (transport.md 4.6).
//
// The remake's additions sit under window 5: the "modified rules" marker and the PATCHES / SPIELREGELN buttons.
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
#include <vector>

#include "factories.hpp"
#include "oa4/app/audio/sound_board.hpp"
#include "oa4/app/session.hpp"
#include "oa4/app/windows/bmp_export.hpp"
#include "oa4/app/windows/system_services.hpp"
#include "oa4/core/log.hpp"
#include "oa4/render/satellite.hpp"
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
constexpr std::int32_t kHatchX1 = 8, kHatchY1 = 40, kHatchX2 = 551, kHatchY2 = 307;
constexpr render::Rect kOverviewView{16, 48, 528, 248};  // 48..575 x 144..391
constexpr render::Rect kLinesView{24, 48, 512, 242};     // 56..567 x 144..385
constexpr render::Rect kBar{9, 297, 542, 10};            // 41..582 x 393..402, black frame, white thumb
constexpr std::uint8_t kBody = 0x0F;
constexpr std::uint8_t kHatchLine = 0x0B;
constexpr std::uint8_t kWhite = 0xBF;
constexpr std::uint8_t kBlack = 0x00;
constexpr std::uint8_t kInk = 0xBB;
constexpr std::uint8_t kYellow = 0xB7;
constexpr std::uint8_t kPlaceholder = 0xE3;  // grey dashes of an empty timetable row
constexpr std::uint8_t kTrainLine = kWhite;
constexpr std::uint8_t kBusLine = 0xFB;
constexpr std::int32_t kCanvas8 = 512;  // 128 cells * 32 px / 8 (the map is 4096 x 2048 px at 1:1 / 16 in height)

// Timetable (page 8): 14 rows of 19 px from y 69 (screen 165), columns of the capture `system/13`.
constexpr std::int32_t kRows = 14;
constexpr std::int32_t kRowY = 69;
constexpr std::int32_t kRowH = 19;
constexpr std::int32_t kColName = 32, kColNameW = 160;    // window relative: 64..223
constexpr std::int32_t kColPlat = 194, kColPlatW = 54;    // 226..279
constexpr std::int32_t kColArrow = 249, kColArrowW = 17;  // 281..297 (yellow)
constexpr std::int32_t kColTime = 268, kColTimeW = 78;    // 300..377
constexpr std::int32_t kColStop = 348, kColStopW = 86;    // 380..465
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

// One 8-bit BMP of a framebuffer rectangle (bottom-up rows padded to 4 bytes). The palette is a grey ramp: the
// remake's window context does not hand out the screen palette (the original's file is not compared yet).
bool write_bmp(const std::filesystem::path& file, const render::Framebuffer8& fb, const render::Rect& r) {
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    std::ofstream out(file, std::ios::binary);
    if (!out) {
        return false;
    }
    const std::uint32_t row = (static_cast<std::uint32_t>(r.w) + 3U) & ~3U;
    const std::uint32_t data = row * static_cast<std::uint32_t>(r.h);
    const std::uint32_t offset = 14 + 40 + 1024;
    auto le32 = [&out](std::uint32_t v) {
        for (int i = 0; i < 4; ++i) {
            out.put(static_cast<char>((v >> (8 * i)) & 0xFFU));
        }
    };
    auto le16 = [&out](std::uint16_t v) {
        out.put(static_cast<char>(v & 0xFFU));
        out.put(static_cast<char>(v >> 8));
    };
    out.write("BM", 2);
    le32(offset + data);
    le32(0);
    le32(offset);
    le32(40);
    le32(static_cast<std::uint32_t>(r.w));
    le32(static_cast<std::uint32_t>(r.h));
    le16(1);
    le16(8);
    le32(0);
    le32(data);
    le32(2835);
    le32(2835);
    le32(256);
    le32(0);
    for (int i = 0; i < 256; ++i) {
        const auto g = static_cast<char>(i);
        out.put(g);
        out.put(g);
        out.put(g);
        out.put(0);
    }
    std::vector<char> line(row, 0);
    for (std::int32_t y = r.h - 1; y >= 0; --y) {
        for (std::int32_t x = 0; x < r.w; ++x) {
            line[static_cast<std::size_t>(x)] = static_cast<char>(fb.at({r.x + x, r.y + y}));
        }
        out.write(line.data(), static_cast<std::streamsize>(line.size()));
    }
    return static_cast<bool>(out);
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
            sys_->close_system_menu();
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
        draw_strip(ctx);
        draw_fmt(ctx, kMenuFmt, menu_at_);
        add_hit_table({ui::make_box(ui::kHitOffset, kHitPatches, kPatchesBox.x, kMenuSize.h + kPatchesBox.y,
                                    kPatchesBox.x + kPatchesBox.w - 1, kMenuSize.h + kPatchesBox.y + kPatchesBox.h - 1,
                                    ui::kFlagHoverGrey),
                       ui::make_box(ui::kHitOffset, kHitTweaks, kTweaksBox.x, kMenuSize.h + kTweaksBox.y,
                                    kTweaksBox.x + kTweaksBox.w - 1, kMenuSize.h + kTweaksBox.y + kTweaksBox.h - 1,
                                    ui::kFlagHoverGrey),
                       ui::HitEntry{}});
        page_open_ = false;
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
        set_hit_offset(page_at_);
        draw_fmt(ctx, 6U + static_cast<std::uint32_t>(page), page_at_);
        if (page != Page::diagram) {
            draw_fmt(ctx, kNameBarFmt, {page_at_.x, page_at_.y + kNameBarDy});
        } else {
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
                changed = overview_event(code);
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
                        std::clamp(first_row_ + (code == 1001 ? -1 : 1), 0, std::max(0, rows_count(ctx) - 1));
                    changed = next != first_row_;
                    first_row_ = next;
                } else if (code >= kHitTrainFirst && code < kHitTrainFirst + kTrains) {
                    changed = vehicle_ != code - kHitTrainFirst;
                    vehicle_ = code - kHitTrainFirst;
                    first_row_ = 0;
                } else if (code >= kHitBusFirst && code < kHitBusFirst + kBuses) {
                    changed = vehicle_ != kTrains + (code - kHitBusFirst);
                    vehicle_ = kTrains + (code - kHitBusFirst);
                    first_row_ = 0;
                }
                break;
        }
        if (changed) {
            repaint(ctx);
        }
        return Step::keep;
    }

    // 1/8, 1/4 and the scroll keys / bar of the 1/4 map.
    bool overview_event(std::uint16_t code) {
        const int before_scale = scale_;
        const render::Point before = scroll_;
        if (code == 1000) {
            scale_ = 8;
        } else if (code == 1001) {
            scale_ = 4;
        } else if (code == ui::event::scroll_left || code == ui::event::scroll_right || code == ui::event::scroll_up ||
                   code == ui::event::scroll_down) {
            const std::int32_t step = 32;
            scroll_.x += code == ui::event::scroll_left ? -step : (code == ui::event::scroll_right ? step : 0);
            scroll_.y += code == ui::event::scroll_up ? -step : (code == ui::event::scroll_down ? step : 0);
        }
        clamp_scroll();
        return scale_ != before_scale || scroll_ != before;
    }

    void clamp_scroll() {
        const std::int32_t canvas_w = scale_ == 4 ? 2 * kCanvas8 : kCanvas8;
        const std::int32_t canvas_h = canvas_w / 2;
        scroll_.x = std::clamp(scroll_.x, 0, std::max(0, canvas_w - kOverviewView.w));
        scroll_.y = std::clamp(scroll_.y, 0, std::max(0, canvas_h - kOverviewView.h));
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
                    sysui::paint_chosen(desk.canvas(), desk.resources().fonts, window, page_at_, scale_ == 8 ? 0U : 1U);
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

    void draw_hatch(ui::Canvas& canvas) const {
        const std::int32_t x1 = page_at_.x + kHatchX1;
        const std::int32_t y1 = page_at_.y + kHatchY1;
        const std::int32_t x2 = page_at_.x + kHatchX2;
        const std::int32_t y2 = page_at_.y + kHatchY2;
        canvas.box(x1, y1, x2, y2, kBody);
        for (std::int32_t y = y1; y <= y2; y += 4) {
            canvas.line(x1, y, x2, y, kHatchLine);
        }
        canvas.line(x1, y2, x2, y2, kHatchLine);
        for (std::int32_t x = x1; x <= x2; x += 4) {
            canvas.line(x, y1, x, y2, kHatchLine);
        }
        canvas.line(x2, y1, x2, y2, kHatchLine);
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

    // Plan view at 1/divisor: every cell is a (32 / d) x (16 / d) block, so the 128 x 128 map is 512 x 256 px at 1/8
    // and 1024 x 512 at 1/4 (the sizes the original's scroll bar shows). The original draws the same extent.
    template <typename Colour>
    static void plan_cells(ui::Canvas& canvas, int divisor, render::Point origin, render::Point scroll,
                           const Colour& colour_of) {
        const std::int32_t w = 32 / divisor;
        const std::int32_t h = std::max(1, 16 / divisor);
        for (int y = 0; y < world::kMapSize; ++y) {
            for (int x = 0; x < world::kMapSize; ++x) {
                const std::optional<std::uint8_t> c = colour_of(x, y);
                if (!c) {
                    continue;
                }
                const std::int32_t px = origin.x + x * w - scroll.x;
                const std::int32_t py = origin.y + y * h - scroll.y;
                canvas.box(px, py, px + w - 1, py + h - 1, *c);
            }
        }
    }

    void draw_overview(WindowContext& ctx, const GameSession* session) {
        ui::Canvas& canvas = ctx.desktop().canvas();
        clamp_scroll();
        const std::int32_t canvas_w = scale_ == 4 ? 2 * kCanvas8 : kCanvas8;
        draw_bar(canvas, kOverviewView.w, canvas_w, scroll_.x);
        const world::GameTables* tables = ctx.game_tables();
        if (session == nullptr || tables == nullptr) {
            return;
        }
        try {
            const render::SatelliteMap sat(tables->satellite);
            const world::MapData map = session->map_data();
            const ui::ClipRect saved = canvas.clip();
            const render::Rect view{page_at_.x + kOverviewView.x, page_at_.y + kOverviewView.y, kOverviewView.w,
                                    kOverviewView.h};
            canvas.set_clip({view.x, view.y, view.x + view.w - 1, view.y + view.h - 1});
            // 1/8 fits the viewport horizontally and sits centred; 1/4 is scrolled.
            const std::int32_t pad = scale_ == 8 ? (kOverviewView.w - kCanvas8) / 2 : 0;
            plan_cells(canvas, scale_, {view.x + pad, view.y}, scroll_,
                       [&](int x, int y) { return std::optional<std::uint8_t>(sat.cell_colour(map, x, y)); });
            canvas.set_clip(saved);
        } catch (const std::exception& e) {
            OA4_LOG_WARN("app", "Spielinfo overview map not drawn: {}", e.what());
        }
    }

    // The vehicles' stops (AS / SB index in table order) a train or bus calls at: nibble != 15 (transport.md 4.6).
    struct Stop {
        int x = 0;
        int y = 0;
        std::string name;
        int hour = -1;  // departure hour, -1 = no fixed time
        bool one_hour = false;
    };

    static std::vector<Stop> stops_of(const sim::transport::Network& net, int slot) {
        std::vector<Stop> out;
        const bool bus = slot >= static_cast<int>(sim::transport::kFirstBusSlot);
        const sim::transport::StopTable& table = bus ? net.bus_stops : net.stations;
        const int index = bus ? slot - static_cast<int>(sim::transport::kFirstBusSlot) : slot;
        for (std::size_t i = 0; i < table.count(); ++i) {
            if (!table.active(i)) {
                break;
            }
            const std::uint8_t byte = table.byte(i, sim::transport::kStopNibbles + static_cast<std::size_t>(index / 2));
            const unsigned nibble = (index % 2 == 0 ? byte : byte >> 4U) & 0x0FU;
            if (nibble == 15) {
                continue;
            }
            Stop s;
            s.x = table.x(i);
            s.y = table.y(i);
            s.name = record_name(table.raw().subspan(i * table.stride() + 0x10, 16));
            if (nibble < 12) {
                const std::uint8_t pm = table.byte(i, sim::transport::kStopPm + static_cast<std::size_t>(i / 8));
                s.hour = static_cast<int>(nibble) + (((pm >> (i % 8)) & 1U) != 0 ? 12 : 0);
            }
            s.one_hour = nibble == 14;
            out.push_back(std::move(s));
        }
        return out;
    }

    void draw_lines(WindowContext& ctx, const GameSession* session) {
        ui::Canvas& canvas = ctx.desktop().canvas();
        const render::Rect view{page_at_.x + kLinesView.x, page_at_.y + kLinesView.y, kLinesView.w, kLinesView.h};
        canvas.box(view.x, view.y, view.x + view.w - 1, view.y + view.h - 1, kBlack);
        draw_bar(canvas, kCanvas8, kCanvas8, 0);
        const world::GameTables* tables = ctx.game_tables();
        if (session == nullptr || tables == nullptr) {
            return;
        }
        try {
            const render::SatelliteMap sat(tables->satellite);
            const world::MapData map = session->map_data();
            const ui::ClipRect saved = canvas.clip();
            canvas.set_clip({view.x, view.y, view.x + view.w - 1, view.y + view.h - 1});
            // Water (level 0 terrain) and cells with track or road; the land stays black.
            plan_cells(canvas, 8, {view.x, view.y}, {0, 0}, [&](int x, int y) -> std::optional<std::uint8_t> {
                if (map.track_entry(x, y) != 0 || map.height_level(x, y) == 0) {
                    const std::uint8_t c = sat.cell_colour(map, x, y);
                    if (c != render::kSatelliteNoColour) {
                        return c;
                    }
                }
                return std::nullopt;
            });
            if (const sim::transport::Network* net = session->network()) {
                draw_routes(canvas, *net, view);
            }
            canvas.set_clip(saved);
        } catch (const std::exception& e) {
            OA4_LOG_WARN("app", "Spielinfo line map not drawn: {}", e.what());
        }
    }

    // One polyline through the stops of every train (or bus), closed again at the first stop.
    void draw_routes(ui::Canvas& canvas, const sim::transport::Network& net, const render::Rect& view) const {
        const int first = lines_buses_ ? static_cast<int>(sim::transport::kFirstBusSlot) : 0;
        const int last = lines_buses_ ? static_cast<int>(sim::transport::kFirstProjectSlot)
                                      : static_cast<int>(sim::transport::kFirstBusSlot);
        auto point = [&view](const Stop& s) { return render::Point{view.x + s.x * 4 + 2, view.y + s.y * 2 + 1}; };
        for (int slot = first; slot < last; ++slot) {
            if (net.vehicles[static_cast<std::size_t>(slot)].model == 0) {
                continue;
            }
            const std::vector<Stop> stops = stops_of(net, slot);
            for (std::size_t i = 0; i + 1 < stops.size() + (stops.size() > 2 ? 1U : 0U); ++i) {
                const render::Point a = point(stops[i]);
                const render::Point b = point(stops[(i + 1) % stops.size()]);
                canvas.line(a.x, a.y, b.x, b.y, lines_buses_ ? kBusLine : kTrainLine);
            }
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
        const std::int32_t y = page_at_.y + kNameBarDy + 13;
        ui::draw_text16(desk.canvas(), *fonts.asc16l, name_of(session->state().city_name), page_at_.x + 105 + 12, y,
                        kInk);
        ui::draw_text16(desk.canvas(), *fonts.asc16l, name_of(session->state().company_name), page_at_.x + 395 + 13, y,
                        kInk);
    }

    // --- timetable ----------------------------------------------------------------------------------------------

    int rows_count(WindowContext& ctx) const {
        const GameSession* session = ctx.session();
        const sim::transport::Network* net = session != nullptr ? session->network() : nullptr;
        if (net == nullptr || net->vehicles[static_cast<std::size_t>(vehicle_)].model == 0) {
            return 0;
        }
        return static_cast<int>(stops_of(*net, vehicle_).size());
    }

    static std::string two_digits(int v) { return (v < 10 ? "0" : "") + std::to_string(v); }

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
            net != nullptr && net->vehicles[static_cast<std::size_t>(vehicle_)].model != 0
                ? &net->vehicles[static_cast<std::size_t>(vehicle_)]
                : nullptr;

        // Column headers: BAHNHOF / HALTESTELLE and the vehicle's name (the FMT window draws the empty boxes).
        const std::string station_label =
            ctx.language() == Language::de ? (bus ? "HALTESTELLE" : "BAHNHOF") : (bus ? "BUS STOP" : "STATION");
        ui::draw_text16(canvas, big, station_label, ox + 32 + 4, oy + 48 + 3, kInk);
        std::string vehicle_name;
        if (vehicle != nullptr) {
            vehicle_name = record_name(vehicle->name);
            const std::int32_t width = 8 * static_cast<std::int32_t>(vehicle_name.size());
            ui::draw_text16(canvas, big, vehicle_name, ox + 194 + (241 - width) / 2, oy + 48 + 3, kInk);
        }
        // ZUGTYP value: the model number, dashes without a vehicle.
        const std::string type = vehicle != nullptr ? std::to_string(vehicle->model) : "-------";
        ui::draw_text16(canvas, big, type, ox + 315 + 12, oy + 12 + 3, kInk);

        // Rows.
        std::vector<Stop> stops;
        if (vehicle != nullptr) {
            stops = stops_of(*net, vehicle_);
        }
        for (int row = 0; row < kRows; ++row) {
            const std::int32_t y = oy + kRowY + row * kRowH;
            const int index = first_row_ + row;
            const bool end_row = vehicle != nullptr && index == static_cast<int>(stops.size());
            const bool filled = index < static_cast<int>(stops.size());
            draw_row(canvas, big, fonts.asc08s, ox, y, filled ? &stops[static_cast<std::size_t>(index)] : nullptr,
                     end_row);
        }
        draw_vehicle_grid(canvas, big, ctx, net, ox, oy);
    }

    void draw_row(ui::Canvas& canvas, const formats::BitmapFont& big, const formats::BitmapFont* small, std::int32_t ox,
                  std::int32_t y, const Stop* stop, bool end_row) const {
        const std::uint8_t fill = end_row ? kBlack : kBody;
        const std::uint8_t ink = end_row ? kWhite : kInk;
        struct Col {
            std::int32_t x;
            std::int32_t w;
        };
        const std::array<Col, 5> cols{{{kColName, kColNameW},
                                       {kColPlat, kColPlatW},
                                       {kColArrow, kColArrowW},
                                       {kColTime, kColTimeW},
                                       {kColStop, kColStopW}}};
        for (std::size_t i = 0; i < cols.size(); ++i) {
            const std::int32_t x = ox + cols[i].x;
            const std::uint8_t cell = i == 2 ? kYellow : fill;
            canvas.box(x, y, x + cols[i].w - 1, y + kRowH - 1, cell);
            if (i != 2) {
                canvas.outline(x - 1, y, x + cols[i].w, y + kRowH - 1, kHatchLine);
            }
        }
        if (stop == nullptr && !end_row) {
            ui::draw_text16(canvas, big, "----------------", ox + kColName + 4, y + 3, kPlaceholder);
            ui::draw_text16(canvas, big, "-", ox + kColPlat + 8, y + 3, kPlaceholder);
            ui::draw_text16(canvas, big, "--:--", ox + kColTime + 6, y + 3, kPlaceholder);
            ui::draw_text16(canvas, big, "-", ox + kColStop + 8, y + 3, kPlaceholder);
            return;
        }
        if (end_row) {
            ui::draw_text16(canvas, big, "----------------", ox + kColName + 4, y + 3, ink);
            ui::draw_text16(canvas, big, "-", ox + kColPlat + 8, y + 3, ink);
            ui::draw_text16(canvas, big, "--:--", ox + kColTime + 6, y + 3, ink);
            ui::draw_text16(canvas, big, "-", ox + kColStop + 8, y + 3, ink);
            return;
        }
        ui::draw_text16(canvas, big, stop->name, ox + kColName + 4, y + 3, ink);
        ui::draw_text16(canvas, big, "1", ox + kColPlat + 8, y + 3, ink);
        if (small != nullptr) {
            ui::draw_text8(canvas, *small, "RANG.", ox + kColPlat + 20, y + 8, ink);
        }
        // The arrow between the platform and the times.
        const std::int32_t ay = y + kRowH / 2;
        canvas.line(ox + kColArrow + 3, ay, ox + kColArrow + 13, ay, kInk);
        canvas.line(ox + kColArrow + 9, ay - 4, ox + kColArrow + 13, ay, kInk);
        canvas.line(ox + kColArrow + 9, ay + 4, ox + kColArrow + 13, ay, kInk);
        const std::string time = stop->hour >= 0 ? two_digits(stop->hour) + ":00" : "--:--";
        ui::draw_text16(canvas, big, time, ox + kColTime + 6, y + 3, ink);
        const std::string stay = stop->one_hour ? "1ST" : "---";
        ui::draw_text16(canvas, big, stay, ox + kColStop + 8, y + 3, ink);
        if (small != nullptr) {
            ui::draw_text8(canvas, *small, "AN", ox + kColTime + 50, y + 8, ink);
            ui::draw_text8(canvas, *small, "ABFH.", ox + kColStop + 40, y + 8, ink);
        }
    }

    void draw_vehicle_grid(ui::Canvas& canvas, const formats::BitmapFont& big, WindowContext& ctx,
                           const sim::transport::Network* net, std::int32_t ox, std::int32_t oy) const {
        const bool de = ctx.language() == Language::de;
        auto title = [&](std::int32_t y, const std::string& label) {
            const std::int32_t x = ox + kGridX;
            canvas.box(x, oy + y, x + kTitleW - 1, oy + y + kTitleH - 1, kWhite);
            canvas.outline(x, oy + y, x + kTitleW - 1, oy + y + kTitleH - 1, kHatchLine);
            const std::int32_t width = 8 * static_cast<std::int32_t>(label.size());
            ui::draw_text16(canvas, big, label, x + (kTitleW - width) / 2, oy + y + 2, kInk);
        };
        title(kTrainTitleY, de ? "ZhGE" : "TRAINS");
        title(kBusTitleY, de ? "BUSSE" : "BUSES");
        for (int slot = 0; slot < kTrains + kBuses; ++slot) {
            const bool bus = slot >= kTrains;
            const int n = bus ? slot - kTrains : slot;
            const render::Rect c = grid_cell(ox + kGridX, oy + (bus ? kBusCellsY : kTrainCellsY), n);
            const bool chosen = slot == vehicle_;
            const bool exists = net != nullptr && net->vehicles[static_cast<std::size_t>(slot)].model != 0;
            canvas.box(c.x, c.y, c.x + c.w - 1, c.y + c.h - 1, chosen ? sysui::kChosenFill : kHatchLine);
            const std::string label = std::to_string(n + 1);
            const std::int32_t width = 8 * static_cast<std::int32_t>(label.size());
            ui::draw_text16(canvas, big, label, c.x + (c.w - width) / 2, c.y - 1,
                            chosen ? kWhite : (exists ? kInk : kBody));
        }
    }

    // --- BMP-ABZUG ----------------------------------------------------------------------------------------------

    void export_bmp(WindowContext& ctx) {
        const render::Rect view = page_ == Page::overview
                                      ? kOverviewView
                                      : (page_ == Page::lines ? kLinesView : render::Rect{0, 40, 560, 312});
        const render::Rect area{page_at_.x + view.x, page_at_.y + view.y, view.w, view.h};
        ui::Desktop& desk = ctx.desktop();
        const std::filesystem::path dir = ctx.export_dir();
        request_bmp_export({.name = "A4", .write = [&desk, area, dir](const std::string& name) {
                                return write_bmp(dir / (name + ".BMP"), desk.canvas().framebuffer(), area);
                            }});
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
    int scale_ = 4;             // MASSSTAB: 8 = 1/8, 4 = 1/4 (the capture's default is 1/4)
    bool lines_buses_ = false;  // ZUEGE / BUSSE of the line map
    int vehicle_ = 0;           // chosen vehicle of the timetable: 0..29 trains, 30..49 buses
    int first_row_ = 0;         // first visible timetable row (DS:0x0320)
    render::Point scroll_{};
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
