// Schedules (package G3, docs/spec/ui.md 16.4, transport.md 4.10): tools 4 / 9 (windows 34 / 39, 36bd:0178 /
// 36bd:1afe) with the month window 28 (SPEZIAL, 36bd:36a2) and the departure-time chooser 23 (36bd:0004).
//
// The stop list is the original's: the route trace of the simulation (transport::stop_list, 3a59:02ea) drives a copy
// of the vehicle through the network and lists the stations it stops at, with platform, arrival hour, departure and
// action. Every button is a sim command: schedule_stop (actions, times, LÖSCHEN, platforms, a station picked on the
// route map, with the rows VERLÄNGERN inserted since the last redraw), schedule_months and vehicle_rename.
//
// Remake, Modern rule switch tweak.freight_stop_control (#200, ui.md 16.4.2, mockup variant A): a freight train's rows
// get two toggles L / A (EN L / U) between the name, cut to 11 characters, and the platform; a click issues
// freight_stop. Switch off or a passenger train: the original's rows, pixel for pixel.
#include <algorithm>
#include <array>
#include <cstdlib>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "../windows/factories.hpp"
#include "../windows/month_chart.hpp"
#include "oa4/app/session.hpp"
#include "oa4/app/texts.hpp"
#include "oa4/app/windows/text_input.hpp"
#include "oa4/core/log.hpp"
#include "oa4/render/satellite.hpp"
#include "oa4/sim/transport/schedule.hpp"
#include "oa4/ui/desktop.hpp"
#include "oa4/ui/fmt_window.hpp"
#include "oa4/ui/number_print.hpp"
#include "tool_session.hpp"
#include "vehicle_ui.hpp"

namespace oa4::app::tools {
namespace {

namespace net = sim::transport;
namespace cmd = sim::cmd;

constexpr std::int32_t kMonthsWindow = 28;
constexpr std::int32_t kHoursWindow = 23;

// Original hit ids of windows 34 / 39 (drawn with hit base 1: the vehicle grid is the first entry, ui.md 16.4).
constexpr std::uint16_t kName = 0x3E9;
constexpr std::uint16_t kSpecial = 0x3EA;
constexpr std::uint16_t kExtend = 0x3EC;
constexpr std::uint16_t kDelete = 0x3ED;
constexpr std::uint16_t kPass = 0x3EE;    // DURCH, action 0
constexpr std::uint16_t kDepart = 0x3F1;  // AB, action 3 (NACH 0x3EF = 1, UMKEHR 0x3F0 = 2)
constexpr std::uint16_t kSet = 0x3F2;     // SETZEN
constexpr std::uint16_t kSetAll = 0x3F3;  // ALLE SET
constexpr std::uint16_t kUp = 0x3F4;
constexpr std::uint16_t kDown = 0x3F6;
constexpr std::uint16_t kPlatformUp = 0x3F8;
constexpr std::uint16_t kPlatformDown = 0x3F9;
constexpr std::uint16_t kOneHour = 0x3FA;  // 1 STUNDE, action 4
constexpr std::uint16_t kFirstRow = 0x100;
constexpr std::uint16_t kRouteMap = 0x7E00;  // remake id of the route-map box (the original reads the mouse, 36bd:28de)

constexpr int kRows = 8;
constexpr std::int32_t kTrackSeries = 9;  // P 79: the stop list's scroll-bar track (ui.md 2.11)
constexpr std::uint8_t kThumbOutline = 0x90;
constexpr int kMaxTop = 0x14;  // 36bd:0390: the scroll top stays at most 20
// The stop rows: 280 x 18 from (40, 205) on the screen, pitch 19 (capture tools/05); cells name, platform, action,
// time, stop length with one-pixel gaps in the window colour.
constexpr render::Point kRowsAt{40, 205};
struct Column {
    std::int32_t dx;
    std::int32_t w;
};
constexpr std::array<Column, 5> kColumns{{{0, 112}, {113, 20}, {134, 17}, {152, 63}, {216, 64}}};
// #200: the name cell 90 wide, the toggles L (x 131) and A / U (x 142), 10 x 18, in the original name cell's space;
// the names start at x 42 with 11 characters, the column letters (ASC08S) stand above the toggles at y 196.
constexpr std::array<Column, 7> kFreightColumns{
    {{0, 90}, {91, 10}, {102, 10}, {113, 20}, {134, 17}, {152, 63}, {216, 64}}};
// The name cell shows the first 12 characters of a stop's name (36bd:12ac; the original in DOSBox, issue #165): a
// 13th would run up to the platform cell's edge.
constexpr std::size_t kNameChars = 12;
constexpr std::size_t kFreightNameChars = 11;
constexpr std::int32_t kNameX = 48;
constexpr std::int32_t kFreightNameX = 42;
constexpr std::int32_t kToggleW = 10;
constexpr std::int32_t kTogglePitch = 11;
constexpr std::int32_t kToggleLetterY = 196;
constexpr render::Rect kToggleHead{131, 195, 21, 9};  // interior in the original (capture tools/05)
// The toggle grid: ids 0x7F00 + 2 x row + column (0 = L, 1 = A / U).
constexpr std::uint16_t kFirstToggle = 0x7F00;
constexpr std::int32_t kToggleKind = kFirstToggle - 246;
// The route map of 36bd:28de / 2e6a: 255 x 121 pixels at (0x148, 0xEB), two pixels per map column, y + 6 = map row.
constexpr render::Rect kRouteMapRect{0x148, 0xEB, 0xFF, 0x79};
// Name button text_input position (36bd:0911).
constexpr render::Point kNameInputAt{120, 143};
// 36bd:11c8: load box, vehicle name (glyph rows, capture tools/05) and the info rows of 1822:2026.
constexpr render::Point kLoadBoxAt{33, 122};
constexpr render::Point kNameAt{136, 126};
constexpr render::Point kInfoAt{24, 126};
// DS:0x4748: action pictogram of each row flag value (1 NACH, 2 UMKEHR, 3 AB; 0 = DURCH rows).
constexpr std::array<int, 16> kFlagIcon{0, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3};

// Pictures of the statistics part (ui.md 16.4): the station picture (36bd:1748, map view clip 328..583 x 114..226;
// an empty row fills (328, 114)-(584, 227) with 0x0B) and the network map (3df6:0b4c at (328, 235)) with the yellow
// cross of the selected stop's station (36bd:2e6a).
constexpr render::Rect kStationPicture{328, 114, 256, 113};
constexpr render::Rect kStationPictureEmpty{328, 114, 257, 114};
constexpr std::uint8_t kStationPictureFill = 0x0B;
constexpr render::Point kNetworkMapAt{328, 235};
constexpr std::int32_t kCrossRight = 582;   // horizontal line x 328..582
constexpr std::int32_t kCrossBottom = 355;  // vertical line y 235..355
constexpr std::uint8_t kCrossColour = 0xB7;
// The Modern note "outside the map" (#192): a bar 20 high at the top of the 255-pixel network map.
constexpr std::int32_t kNoteMapWidth = 255;
constexpr std::int32_t kNotePad = 4;
constexpr std::int32_t kNoteHeight = 20;
// The camera of the station picture: top-left cell (x - 13, y - level - 25) of the station's anchor.
constexpr int kCameraDx = 13;
constexpr int kCameraDy = 25;

[[nodiscard]] bool is_bus(int slot) noexcept {
    return slot >= 0 && net::is_bus_slot(static_cast<unsigned>(slot));
}
[[nodiscard]] const net::StopTable& table_of(const net::Network& n, int slot) {
    return is_bus(slot) ? n.bus_stops : n.stations;
}

// The test of 2965:01e0 and 36bd:082a: a bought vehicle whose head car stands at x and y 1..124.
[[nodiscard]] bool placed(const net::Vehicle& v) noexcept {
    return v.model != 0 && v.cars[0].x > 0 && v.cars[0].x < 0x7D && v.cars[0].y > 0 && v.cars[0].y < 0x7D;
}

// Waiting outside the map behind a map-edge portal (transport.md 4.5): its cars stand on the portal cell.
[[nodiscard]] bool outside_map(const net::Vehicle& v) noexcept {
    return v.model != 0 && v.on_map() && (v.flags & net::kFlagOutside) != 0;
}

// Modern (#192): every bought vehicle on the map has a schedule, also one at or behind a portal in the edge band,
// which the original's test above refuses (verified headless: no message, the grid click does nothing). Nothing in
// the window uses the vehicle's position (the pictures show the stops' stations).
[[nodiscard]] bool selectable(const net::Vehicle& v, bool modern) noexcept {
    return modern ? v.model != 0 && v.on_map() : placed(v);
}

[[nodiscard]] std::pair<int, int> game_time(WindowContext& ctx) {
    const GameSession* s = ctx.session();
    if (s == nullptr) {
        return {0, 0};
    }
    return {s->state().hour, s->state().sub_tick};
}

// The list as the window shows it: the trace plus the rows VERLÄNGERN inserted since.
[[nodiscard]] net::StopList shown_list(WindowContext& ctx, const net::Network& n, int slot) {
    const auto [hour, sub] = game_time(ctx);
    net::StopList list = net::stop_list(n, static_cast<unsigned>(slot), hour, sub);
    const std::uint32_t ext = schedule_selection().extend;
    for (unsigned k = 0; k < 4; ++k) {
        (void)net::stop_list_extend(list, static_cast<int>((ext >> (8 * k)) & 0xFFU));
    }
    return list;
}

// Issues a schedule_stop command (and shows the original's message when it is refused). The window's pending
// VERLÄNGERN rows are part of the command, then the list is rebuilt and they are gone (36bd:3272).
cmd::Result issue_stop(WindowContext& ctx, int slot, int edit, int row, int value) {
    ScheduleSelection& sel = schedule_selection();
    const cmd::ScheduleStop c{
        .slot = slot, .edit = edit, .row = row, .value = value, .extend = static_cast<std::int32_t>(sel.extend)};
    const cmd::Result r = ctx.issue(c);
    OA4_LOG_INFO("app", "schedule: {} -> {}", cmd::to_string(cmd::Command{c}), cmd::reason_name(r.reason));
    if (r.reason != cmd::Reason::no_effect) {
        sel.extend = 0xFFFFFFFFU;
    }
    if (r.message_a != 0 || r.message_b != 0) {
        ctx.message(r.message_a, r.message_b);
    }
    return r;
}

class ScheduleWindow final : public GameWindow {
public:
    explicit ScheduleWindow(const WindowEntry& entry)
        : bus_(entry.fmt_id == 39), fmt_id_(static_cast<std::uint32_t>(entry.fmt_id)) {
        grid_.buses = bus_;
        grid_.columns = 10;
        grid_.rows = 3;
        set_wheel_codes(kUp, kDown);  // the stop list
    }

    // Better menus (#143): the window may stand beside the left menu, which then stays clickable.
    [[nodiscard]] bool passes_menu_clicks() const noexcept override { return dx_ > 0; }

    Step open(WindowContext& ctx) override {
        OA4_LOG_SCOPE("ScheduleWindow::open", "window={}", fmt_id_);
        const net::Network* n = ctx.network();
        modern_ = ctx.modern_ui();
        grid_.bus_count = bus_slots(n);  // 30 with tweak.more_buses (#377): the 10 x 3 grid holds them all
        if (n == nullptr || !pick_vehicle(*n)) {
            // Capture notes (INDEX tools): the bus schedule opens nothing without buses.
            OA4_LOG_INFO("app", "schedule window {}: no {} bought, nothing opens", fmt_id_, bus_ ? "bus" : "train");
            return Step::close;
        }
        try {
            at_ = window_origin(ctx, fmt_window_size(ctx, fmt_id_));
            dx_ = at_.x - kToolWindowAt.x;
            grid_.at = {at_.x + 8, at_.y + 32};  // P 2 / 3 at (8, 32): cells from (8, 54)
            draw_fmt(ctx, fmt_id_, at_, 1);
        } catch (const std::exception& e) {
            OA4_LOG_ERROR("app", "schedule: A4.FMT window {} not drawn ({})", fmt_id_, e.what());
            return Step::close;
        }
        schedule_selection().extend = 0xFFFFFFFFU;
        ui::HitEntry rows;
        rows.kind = 10;  // ids 0x100 + row
        rows.columns = 1;
        rows.cell_w = 280;
        rows.gap_x = 1;
        rows.rows = kRows;
        rows.cell_h = 18;
        rows.gap_y = 1;
        rows.x0 = kRowsAt.x + dx_;
        rows.y0 = kRowsAt.y;
        ui::HitEntry map;
        map.kind = ui::kHitAbsolute;
        map.id = kRouteMap;
        map.x1 = kRouteMapRect.x + dx_;
        map.y1 = kRouteMapRect.y;
        map.x2 = kRouteMapRect.x + dx_ + kRouteMapRect.w - 1;
        map.y2 = kRouteMapRect.y + kRouteMapRect.h - 1;
        // #200: the toggles come before the rows (the first hit wins); only with the switch on.
        ui::HitEntry toggles;
        toggles.kind = freight_switch(ctx) ? kToggleKind : -kToggleKind;
        toggles.columns = 2;
        toggles.cell_w = kToggleW;
        toggles.gap_x = kTogglePitch - kToggleW;
        toggles.rows = kRows;
        toggles.cell_h = 18;
        toggles.gap_y = 1;
        toggles.x0 = kRowsAt.x + kFreightColumns[1].dx + dx_;
        toggles.y0 = kRowsAt.y;
        add_hit_table({grid_.hit_entry(), toggles, rows, map, ui::HitEntry{}});
        refresh(ctx);
        draw_all(ctx);
        return Step::keep;
    }

    Step on_event(WindowContext& ctx, std::uint16_t code) override {
        const net::Network* n = ctx.network();
        if (n == nullptr) {
            return Step::keep;
        }
        ScheduleSelection& sel = schedule_selection();
        if (const std::optional<int> s = grid_.slot_of(code)) {
            if (!selectable(n->vehicles[static_cast<std::size_t>(*s)], modern_)) {
                return Step::keep;  // 36bd:082a: only a bought vehicle on the map has a schedule
            }
            slot() = *s;
            sel.first_row = 0;
            sel.row = 0;
            sel.extend = 0xFFFFFFFFU;
            refresh(ctx);
            draw_all(ctx);
            return Step::keep;
        }
        if (code >= kFirstToggle && code < kFirstToggle + 2 * kRows) {
            const int r = (code - kFirstToggle) / 2;
            if (!toggle(ctx, *n, r, (code - kFirstToggle) % 2)) {
                return on_event(ctx, static_cast<std::uint16_t>(kFirstRow + r));  // no toggle there: a row click
            }
            return Step::keep;
        }
        if (code >= kFirstRow && code < kFirstRow + kRows) {
            sel.row = code - kFirstRow;
            draw_rows(ctx);
            draw_station(ctx);
            return Step::keep;
        }
        const int row = sel.first_row + sel.row;
        switch (code) {
            case kName:
                rename(ctx);
                return Step::keep;
            case kSpecial:
                sel.target_slot = slot();
                ctx.open_window("schedule_months");
                return Step::keep;
            case kSet:
            case kSetAll:
                if (code == kSetAll || !list_.rows[static_cast<std::size_t>(row)].empty()) {
                    sel.target_slot = slot();
                    sel.edit = code == kSet ? 1 : 2;
                    sel.edit_row = code == kSet ? row : sel.first_row;
                    ctx.open_window("schedule_hours");
                }
                return Step::keep;
            case kOneHour:
                (void)issue_stop(ctx, slot(), 0, row, 4);
                changed(ctx);
                return Step::keep;
            case kExtend: {
                net::StopList probe = list_;
                if (net::stop_list_extend(probe, row)) {
                    add_extend(row);
                    refresh(ctx);
                    draw_rows(ctx);
                }
                return Step::keep;
            }
            case kDelete:
                (void)issue_stop(ctx, slot(), 3, row, 0);
                clamp_top();
                changed(ctx);
                return Step::keep;
            case kPlatformUp:
            case kPlatformDown:
                if (!bus_) {
                    (void)issue_stop(ctx, slot(), code == kPlatformUp ? 4 : 5, row, 0);
                    changed(ctx);
                }
                return Step::keep;
            case kUp:
            case kDown:
                scroll(code == kUp ? -1 : 1);
                draw_rows(ctx);
                draw_station(ctx);
                return Step::keep;
            case kRouteMap:
                pick_station(ctx, *n, row);
                return Step::keep;
            default:
                if (code >= kPass && code <= kDepart) {
                    (void)issue_stop(ctx, slot(), 0, row, code - kPass);
                    changed(ctx);
                }
                return Step::keep;
        }
    }

    [[nodiscard]] bool wheel_can_scroll(WindowContext& /*ctx*/, int dir) override {
        const ScheduleSelection& sel = schedule_selection();
        return dir < 0 ? sel.first_row > 0 : sel.first_row < max_top();
    }
    // Issue 82: the same as a click on the neighbouring stop row.
    bool wheel_select(WindowContext& ctx, int dir) override {
        const ScheduleSelection& sel = schedule_selection();
        const int row = sel.row + dir;
        if (row < 0 || row >= kRows || sel.first_row + row > net::stop_list_last(list_)) {
            return false;
        }
        on_event(ctx, static_cast<std::uint16_t>(kFirstRow + row));
        return true;
    }

    void on_poll(WindowContext& ctx) override {
        ScheduleSelection& sel = schedule_selection();
        if (sel.changed) {
            sel.changed = false;
            changed(ctx);
        }
    }

    Step on_resume(WindowContext& ctx) override {
        if (pending_name_) {
            const cmd::VehicleRename c{.slot = slot(), .name = cmd::make_name_text(*pending_name_)};
            pending_name_.reset();
            const cmd::Result r = ctx.issue(c);
            OA4_LOG_INFO("app", "schedule: {} -> {}", cmd::to_string(cmd::Command{c}), cmd::reason_name(r.reason));
            draw_vehicle(ctx);
        }
        return Step::keep;
    }

private:
    // #200: the switch of the per-stop freight toggles.
    [[nodiscard]] static bool freight_switch(WindowContext& ctx) {
        const net::Network* n = ctx.network();
        return n != nullptr && net::freight_stops_on(n->rules);
    }
    // The toggles are shown: the switch is on and the window shows a freight train.
    [[nodiscard]] bool freight_rows(WindowContext& ctx) const {
        const net::Vehicle* v = bus_ ? nullptr : vehicle(ctx, slot());
        return v != nullptr && freight_switch(ctx) && net::is_freight_model(v->model);
    }

    // A click on toggle `column` (0 L, 1 A / U) of visible row `r`: freight_stop with that permission flipped. False
    // when the row has no toggle (switch off, passenger train, empty or DURCH row).
    bool toggle(WindowContext& ctx, const net::Network& n, int r, int column) {
        const int index = schedule_selection().first_row + r;
        if (!freight_rows(ctx) || index >= static_cast<int>(net::kStopRows)) {
            return false;
        }
        const net::StopRow& row = list_.rows[static_cast<std::size_t>(index)];
        if (row.empty() || row.flags == 0 || row.station >= net::kStationCount) {
            return false;
        }
        const std::uint8_t blocked = n.freight.blocked[static_cast<std::size_t>(slot())][row.station];
        const auto flipped = static_cast<std::uint8_t>(
            blocked ^ (column == 0 ? net::FreightStops::kNoLoad : net::FreightStops::kNoUnload));
        const cmd::FreightStop c{.slot = slot(),
                                 .stop = row.station,
                                 .load = (flipped & net::FreightStops::kNoLoad) == 0 ? 1 : 0,
                                 .unload = (flipped & net::FreightStops::kNoUnload) == 0 ? 1 : 0};
        const cmd::Result res = ctx.issue(c);
        OA4_LOG_INFO("app", "schedule: {} -> {}", cmd::to_string(cmd::Command{c}), cmd::reason_name(res.reason));
        schedule_selection().row = r;
        draw_rows(ctx);
        draw_station(ctx);
        return true;
    }

    [[nodiscard]] int& slot() const noexcept {
        return bus_ ? schedule_selection().bus_slot : schedule_selection().slot;
    }

    // ui_get_event 2965:01e0 on event 0x104 / 0x109: every opening shows the first vehicle of the class that is
    // bought and placed (head car at x and y 1..124; Modern: any on the map, #192), not the one chosen before or in
    // the right panel. False when there is none: the event is dropped and nothing opens. The scroll top and the
    // selected row stay.
    bool pick_vehicle(const net::Network& n) {
        for (int i = 0; i < grid_.slots(); ++i) {
            if (selectable(n.vehicles[static_cast<std::size_t>(grid_.slot_at(i))], modern_)) {
                slot() = grid_.slot_at(i);
                return true;
            }
        }
        return false;
    }

    void refresh(WindowContext& ctx) {
        const net::Network* n = ctx.network();
        if (n != nullptr) {
            list_ = shown_list(ctx, *n, slot());
        }
    }

    // After a command: the list is rebuilt and redrawn (36bd:3272).
    void changed(WindowContext& ctx) {
        refresh(ctx);
        draw_rows(ctx);
        draw_station(ctx);
    }

    static void add_extend(int row) {
        ScheduleSelection& sel = schedule_selection();
        for (unsigned k = 0; k < 4; ++k) {
            if (((sel.extend >> (8 * k)) & 0xFFU) == 0xFFU) {
                sel.extend = (sel.extend & ~(0xFFU << (8 * k))) | (static_cast<std::uint32_t>(row) << (8 * k));
                return;
            }
        }
        OA4_LOG_WARN("app", "schedule: more than four VERLÄNGERN rows before an edit; row {} not kept", row);
    }

    void rename(WindowContext& ctx) {
        const net::Vehicle* v = vehicle(ctx, slot());
        if (v == nullptr || v->model == 0) {
            return;
        }
        request_text_input({.at = kNameInputAt,
                            .text = vehicle_name(*v),
                            .max_length = static_cast<std::size_t>(cmd::NameText::kMaxLength),
                            .on_accept = [this](const std::string& s) { pending_name_ = s; }});
        ctx.open_window("text_input");
    }

    // 36bd:28de: the station nearest to the click (map column = pixel x / 2, map row = pixel y + 6) replaces the
    // selected row's station; the router does the rest.
    void pick_station(WindowContext& ctx, const net::Network& n, int row) {
        const render::Point m = ctx.desktop().input().position();
        const int px = (m.x - kRouteMapRect.x - dx_) / 2;
        const int py = m.y - kRouteMapRect.y + 6;
        const net::StopTable& t = table_of(n, slot());
        int best = 0x7FFF;
        int pick = -1;
        for (std::size_t i = 0; i < t.count(); ++i) {
            if (!t.active(i)) {
                continue;
            }
            const int d = std::abs(py - t.y(i)) + std::abs(px - t.x(i));
            if (d < best) {
                best = d;
                pick = static_cast<int>(i);
            }
        }
        if (pick >= 0) {
            (void)issue_stop(ctx, slot(), 6, row, pick);
            changed(ctx);
        }
    }

    void scroll(int delta) {
        ScheduleSelection& sel = schedule_selection();
        sel.first_row = std::clamp(sel.first_row + delta, 0, max_top());
    }
    [[nodiscard]] int max_top() const { return std::clamp(net::stop_list_last(list_) - kRows + 1, 0, kMaxTop); }
    void clamp_top() const {
        ScheduleSelection& sel = schedule_selection();
        sel.first_row = std::clamp(sel.first_row, 0, max_top());
    }

    void draw_all(WindowContext& ctx) {
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        const bool hovered = desk.hover().suspend(desk.canvas());
        draw_vehicle_grid(ctx, grid_, slot());
        draw_vehicle(ctx);
        draw_rows(ctx);
        draw_station(ctx);
        desk.hover().resume(desk.canvas(), hovered);
    }

    // 36bd:11c8: the load box (1822:1df0 at (33, 122)), the name (at (136, 126)) on the name button (106, 106) and
    // the TYP / KM/H / ST rows (1822:2026 at (24, 126)) over the rules of P 6.
    void draw_vehicle(WindowContext& ctx) const {
        const net::Vehicle* v = vehicle(ctx, slot());
        ui::Canvas& canvas = ctx.desktop().canvas();
        const formats::BitmapFont* f16 = ctx.desktop().resources().fonts.asc16l;
        const render::Rect name{at_.x + 106, at_.y + 106, 198, 20};
        canvas.box(name.x + 1, name.y + 1, name.x + name.w - 2, name.y + name.h - 2, vcolour::cell);
        draw_info_frames(ctx, fmt_id_, at_);
        draw_load_box(ctx, v, {kLoadBoxAt.x + dx_, kLoadBoxAt.y});
        if (f16 != nullptr && v != nullptr) {
            ui::draw_text16(canvas, *f16, vehicle_name(*v), kNameAt.x + dx_, kNameAt.y, ui::colour::black);
        }
        draw_vehicle_info(ctx, v, kInfoAt.x - 1 + dx_, kInfoAt.y + 20, -1);
    }

    // The rows of 36bd:12ac: name, platform + 1, action pictogram (DS:0x4748), arrival hour (AB rows "--:--"),
    // departure (one-hour rows "1ST"); a DURCH row shows the pass marks in both time cells.
    void draw_rows(WindowContext& ctx) const {
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        const bool hovered = desk.hover().suspend(desk.canvas());
        ui::Canvas& canvas = desk.canvas();
        const formats::BitmapFont* f16 = desk.resources().fonts.asc16l;
        const net::Network* n = ctx.network();
        const ScheduleSelection& sel = schedule_selection();
        const bool freight = freight_rows(ctx);
        const std::span<const Column> columns =
            freight ? std::span<const Column>(kFreightColumns) : std::span<const Column>(kColumns);
        if (freight_switch(ctx)) {
            draw_toggle_head(ctx, freight);
        }
        for (int r = 0; r < kRows; ++r) {
            const std::int32_t y = kRowsAt.y + 19 * r;
            const int index = sel.first_row + r;
            const bool in_list = index < static_cast<int>(net::kStopRows);
            const bool empty = !in_list || list_.rows[static_cast<std::size_t>(index)].empty();
            if (freight_switch(ctx)) {
                // The cells move with the toggles: the original name cell's space starts in the window colour.
                canvas.box(kRowsAt.x + dx_, y, kRowsAt.x + dx_ + kColumns[0].w - 1, y + 17, vcolour::interior);
            }
            // 36bd:12ac: the five cells in 0x0B; an empty row in 0x0F with a 0x0B outline.
            for (const Column& c : columns) {
                const std::int32_t x1 = kRowsAt.x + dx_ + c.dx;
                const std::int32_t x2 = x1 + c.w - 1;
                canvas.box(x1, y, x2, y + 17, empty ? vcolour::interior : vcolour::cell);
                if (empty) {
                    canvas.outline(x1, y, x2, y + 17, vcolour::cell);
                }
            }
            if (!in_list || f16 == nullptr || n == nullptr) {
                continue;
            }
            const net::StopRow& row = list_.rows[static_cast<std::size_t>(index)];
            if (row.empty()) {
                continue;
            }
            const net::StopTable& table = table_of(*n, slot());
            std::string name = stop_name(table, row.station);
            if (name.empty()) {
                name = std::format("{:02}", row.station);
            }
            name.resize(std::min<std::size_t>(name.size(), freight ? kFreightNameChars : kNameChars));
            // 36bd:12ac: the name (28ad:0a08 at x 48), platform (number_print, last cell x 160), times and "1ST"
            // (cells from x 200 / 264) have their glyph rows 3 below the row top; the strings of 28ad:046c ("qq qq")
            // and the glyphs of 2965:418f (action pictogram at x 174 / 182, the marks 'q' at 179, 'r' (AV) at 242,
            // 't' (DP) at 306) 1 below it.
            const auto text = [&](const std::string& s, std::int32_t x, std::int32_t dy) {
                ui::draw_text16(canvas, *f16, s, x + dx_, y + dy, ui::colour::black);
            };
            text(name, freight ? kFreightNameX : kNameX, 3);
            text(std::to_string(row.platform + 1), 160, 3);
            if (row.flags == 0) {  // DURCH: one pass mark instead of the action, pass marks in both time cells
                text("q", 179, 1);
                text("qq qq", 200, 1);
                text("qq qq", 264, 1);
                continue;
            }
            const int action = kFlagIcon[row.flags & 15U];
            text(std::string{static_cast<char>(0x80 + 2 * action), static_cast<char>(0x81 + 2 * action)}, 174, 1);
            text(row.flags < net::kRowStart ? std::format("{:02}:00", row.hour) : std::string{"--:--"}, 200, 3);
            text("r", 242, 1);
            text((row.flags & net::kRowHour) == 0 ? std::format("{:02}:00", row.departure)
                                                  : ui_text(ctx, fmt_id_, "1ST", "1HR"),
                 264, 3);
            text("t", 306, 1);
        }
        mark_box(ctx, {kRowsAt.x + dx_, kRowsAt.y + 19 * sel.row, 280, 18}, true);
        if (freight && n != nullptr && f16 != nullptr) {
            draw_toggles(ctx, *n, *f16);  // after the mark: a toggle keeps its own colours in the selected row
        }
        draw_scroll_bar(ctx);
        desk.hover().resume(desk.canvas(), hovered);
    }

    // #200: the column letters L and A / U above the toggles (cleared again for a passenger train).
    void draw_toggle_head(WindowContext& ctx, bool freight) const {
        ui::Canvas& canvas = ctx.desktop().canvas();
        const std::int32_t x = kToggleHead.x + dx_;
        canvas.box(x, kToggleHead.y, x + kToggleHead.w - 1, kToggleHead.y + kToggleHead.h - 1, vcolour::interior);
        const formats::BitmapFont* f8 = ctx.desktop().resources().fonts.asc08s;
        if (freight && f8 != nullptr) {
            ui::draw_text8(canvas, *f8, "L", x + 2, kToggleLetterY, ui::colour::black);
            ui::draw_text8(canvas, *f8, ui_text(ctx, fmt_id_, "A", "U"), x + 2 + kTogglePitch, kToggleLetterY,
                           ui::colour::black);
        }
    }

    // #200: the toggles of the stop rows: allowed = green 0xCB with a white letter (like a marked button), not allowed
    // = window colour with a grey letter; a DURCH row (no stop) keeps the plain cells of its row.
    void draw_toggles(WindowContext& ctx, const net::Network& n, const formats::BitmapFont& f16) const {
        ui::Canvas& canvas = ctx.desktop().canvas();
        const ScheduleSelection& sel = schedule_selection();
        const std::string letters = std::string{"L"} + ui_text(ctx, fmt_id_, "A", "U");
        for (int r = 0; r < kRows; ++r) {
            const int index = sel.first_row + r;
            if (index >= static_cast<int>(net::kStopRows)) {
                break;
            }
            const net::StopRow& row = list_.rows[static_cast<std::size_t>(index)];
            if (row.empty() || row.flags == 0 || row.station >= net::kStationCount) {
                continue;  // a DURCH row keeps the plain cells of its row
            }
            const std::int32_t y = kRowsAt.y + 19 * r;
            const std::uint8_t blocked = n.freight.blocked[static_cast<std::size_t>(slot())][row.station];
            for (int k = 0; k < 2; ++k) {
                const std::int32_t x = kRowsAt.x + dx_ + kFreightColumns[1].dx + kTogglePitch * k;
                const bool on = (blocked & (k == 0 ? net::FreightStops::kNoLoad : net::FreightStops::kNoUnload)) == 0;
                canvas.box(x, y, x + kToggleW - 1, y + 17, on ? vcolour::selected : vcolour::interior);
                ui::draw_text16(canvas, f16, letters.substr(static_cast<std::size_t>(k), 1), x + 1, y + 3,
                                on ? vcolour::marked_text : vcolour::cell);
            }
        }
    }

    // 337a:000e(24, 224, last index, 8, 9, scroll top) and 337a:02fa: the track of P 79 (series 9: 3 x 28 cells of 4
    // px) between the arrows, x 24..36, y 225..335, with the white thumb (outline 0x90) of 8 rows of the last index.
    void draw_scroll_bar(WindowContext& ctx) const {
        ui::Canvas& canvas = ctx.desktop().canvas();
        const std::int32_t x1 = 24 + dx_;
        constexpr std::int32_t y1 = 225;
        const std::int32_t x2 = x1 + 4 * 3;
        constexpr std::int32_t y2 = y1 + 4 * 28 - 2;
        const std::int32_t total = net::stop_list_last(list_);
        const std::int32_t top = schedule_selection().first_row;
        const std::int32_t thumb = (y2 - y1) * kRows / total;
        canvas.box(x1, y1 - 1, x2, y2, vcolour::interior);
        chart::draw_grid(canvas, x1, y1 - 1, kTrackSeries);
        canvas.line(x1, y1 - 1, x2, y1 - 1, vcolour::cell);
        canvas.line(x1, y2 + 1, x2, y2 + 1, vcolour::cell);
        const std::int32_t t = total - top == kRows ? y2 - thumb : ((y2 - y1) * top / total) + y1;
        canvas.box(x1, t, x2, t + thumb, vcolour::white);
        canvas.outline(x1, t, x2, t + thumb, kThumbOutline);
    }

    // BAHNHOF / HALTESTELLE statistics of the selected row's station (36bd:1748; passengers = stat 6 x 10, freight =
    // stat 10 x 10, rank = 1 + stations with more revenue, stat 8 - the rank routine 1142:1136 is not traced).
    void draw_station(WindowContext& ctx) const {
        const net::Network* n = ctx.network();
        const formats::BitmapFont* f16 = ctx.desktop().resources().fonts.asc16l;
        if (n == nullptr || f16 == nullptr) {
            return;
        }
        const ScheduleSelection& sel = schedule_selection();
        const net::StopTable& table = table_of(*n, slot());
        ui::Canvas& canvas = ctx.desktop().canvas();
        const int index = sel.first_row + sel.row;
        const bool has = index < static_cast<int>(net::kStopRows) &&
                         !list_.rows[static_cast<std::size_t>(index)].empty() &&
                         list_.rows[static_cast<std::size_t>(index)].station < table.count();
        const std::size_t stop = has ? list_.rows[static_cast<std::size_t>(index)].station : 0U;
        // 36bd:1748: an empty row leaves the name and the numbers as they were (only the pictures change).
        if (has) {
            canvas.box(415 + dx_, 27, 575 + dx_, 42, vcolour::white);
            ui::draw_text16(canvas, *f16, stop_name(table, stop), 415 + dx_, 29, ui::colour::black);
            std::int32_t rank = 1;
            for (std::size_t i = 0; i < table.count(); ++i) {
                if (table.active(i) && table.stat(i, net::kStatRevenue) > table.stat(stop, net::kStatRevenue)) {
                    ++rank;
                }
            }
            // Passengers and freight by 28ad:00e6 (grey, units cell: the stat x 10, 10 cells), the rank by 28ad:066e
            // (mode 1, 5 cells); last cells at x 568, rows y 53 / 72 / 91 (buses: passengers, rank).
            const auto stat = [&](std::size_t k) { return static_cast<std::int32_t>(table.stat(stop, k)); };
            const auto money = [&](std::int32_t v, std::int32_t y) {
                draw_field(ctx, ui::number_cells(v, 10, ui::number_format::grey_plain), 568 + dx_, y, 10,
                           vcolour::interior);
            };
            money(stat(net::kStatPassengers), 53);
            if (bus_) {
                draw_count(ctx, rank, 568 + dx_, 72, 5);
            } else {
                money(stat(net::kStatFreight), 72);
                draw_count(ctx, rank, 568 + dx_, 91, 5);
            }
        }
        draw_pictures(ctx, table, has ? std::optional<std::size_t>{stop} : std::nullopt);
    }

    // Station picture, network map and cross (ui.md 16.4). The original draws the station picture only after the
    // mouse has rested for 500 polls of its loop; the remake draws it at once.
    void draw_pictures(WindowContext& ctx, const net::StopTable& table, std::optional<std::size_t> stop) const {
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        const bool hovered = desk.hover().suspend(desk.canvas());
        render::Framebuffer8& fb = desk.canvas().framebuffer();
        std::int32_t sx = 0;
        std::int32_t sy = 0;
        if (stop) {
            sx = table.x(*stop);
            sy = table.y(*stop);
            const std::int32_t level = table.level(*stop);
            ctx.draw_map_preview({kStationPicture.x + dx_, kStationPicture.y, kStationPicture.w, kStationPicture.h},
                                 {sx - kCameraDx, sy - level - kCameraDy}, {0, 0});
        } else {
            fb.fill_rect(
                {kStationPictureEmpty.x + dx_, kStationPictureEmpty.y, kStationPictureEmpty.w, kStationPictureEmpty.h},
                kStationPictureFill);
        }
        const world::GameTables* tables = ctx.game_tables();
        const GameSession* session = ctx.session();
        if (tables != nullptr && session != nullptr) {
            try {
                const render::SatelliteMap sat(tables->satellite);
                sat.draw_route_map(fb, session->map_data(), {kNetworkMapAt.x + dx_, kNetworkMapAt.y});
                if (stop) {
                    // 36bd:2e6a: x = 328 + 2 x; y = 235 + y - 6 for y > 6, else 235 + y.
                    const std::int32_t cx = kNetworkMapAt.x + dx_ + 2 * sx;
                    const std::int32_t cy = kNetworkMapAt.y + (sy > 6 ? sy - 6 : sy);
                    fb.fill_rect({kNetworkMapAt.x + dx_, cy, kCrossRight - kNetworkMapAt.x + 1, 1}, kCrossColour);
                    fb.fill_rect({cx, kNetworkMapAt.y, 1, kCrossBottom - kNetworkMapAt.y + 1}, kCrossColour);
                }
            } catch (const std::exception& e) {
                OA4_LOG_WARN("app", "schedule: network map not drawn ({})", e.what());
            }
        }
        draw_outside_note(ctx);
        desk.hover().resume(desk.canvas(), hovered);
    }

    // Modern (#192): while the vehicle waits outside the map, a white bar at the top of the network map says so
    // ("ZUG AUSSERHALB DER KARTE"), centred, cut to the map's width (a mod's longer text).
    void draw_outside_note(WindowContext& ctx) const {
        const net::Vehicle* v = vehicle(ctx, slot());
        const formats::BitmapFont* f16 = ctx.desktop().resources().fonts.asc16l;
        if (!modern_ || v == nullptr || !outside_map(*v) || f16 == nullptr) {
            return;
        }
        std::string note = text(bus_ ? Text::bus_outside : Text::train_outside, ctx.language());
        constexpr auto kMaxChars = static_cast<std::size_t>((kNoteMapWidth - 2 * kNotePad) / 8);  // ASC16L advance 8
        note.resize(std::min(note.size(), kMaxChars));
        const auto w = static_cast<std::int32_t>(8 * note.size()) + 2 * kNotePad;
        const std::int32_t x = kNetworkMapAt.x + dx_ + (kNoteMapWidth - w) / 2;
        const std::int32_t y = kNetworkMapAt.y + 2;
        ui::Canvas& canvas = ctx.desktop().canvas();
        canvas.box(x, y, x + w - 1, y + kNoteHeight - 1, vcolour::white);
        canvas.outline(x, y, x + w - 1, y + kNoteHeight - 1, vcolour::cell);
        ui::draw_text16(canvas, *f16, note, x + kNotePad, y + 3, ui::colour::black);
    }

    bool bus_;
    std::uint32_t fmt_id_;
    VehicleGrid grid_;
    render::Point at_ = kToolWindowAt;  // top-left corner of the window
    std::int32_t dx_ = 0;               // its shift against kToolWindowAt (#143)
    net::StopList list_{};
    std::optional<std::string> pending_name_;
    bool modern_ = false;  // a Modern run (#192): vehicles outside the map have a schedule too
};

// Both choosers open at (232, 74) (36bd:0004 / 36bd:36a2; verified: headless DOSBox captures 2026-12-06).
constexpr render::Point kChooserAt{232, 74};

// Window 28 SPEZIAL (36bd:36a2): the A4.FMT window with the twelve month buttons 1..12, green = FÄHRT (runs),
// grey = NICHT (AT 0x23 mask bit m - 1 set). The opening recolours only the running months, in order; a click
// recolours only the clicked button (1822:1362 with the range m..m), so a neighbour's shared edge column keeps the
// colour of the last button recoloured over it.
class MonthsWindow final : public GameWindow {
public:
    Step open(WindowContext& ctx) override {
        try {
            draw_fmt(ctx, kMonthsWindow, kChooserAt);
        } catch (const std::exception& e) {
            OA4_LOG_ERROR("app", "schedule: A4.FMT window 28 not drawn ({})", e.what());
            return Step::close;
        }
        const net::Vehicle* v = vehicle(ctx, schedule_selection().target_slot);
        const std::uint16_t mask = v != nullptr ? v->month_mask : 0;
        for (int m = 0; m < 12; ++m) {
            if (((mask >> m) & 1U) == 0) {
                recolour(ctx, m, true);
            }
        }
        return Step::keep;
    }

    Step on_event(WindowContext& ctx, std::uint16_t code) override {
        const int month = code - 1000;
        const net::Vehicle* v = vehicle(ctx, schedule_selection().target_slot);
        if (month < 0 || month >= 12 || v == nullptr || v->model == 0) {
            return Step::keep;
        }
        const int mask = (v->month_mask & 0xFFF) ^ (1 << month);
        const cmd::ScheduleMonths c{.slot = schedule_selection().target_slot, .mask = mask};
        const cmd::Result r = ctx.issue(c);
        OA4_LOG_INFO("app", "schedule: {} -> {}", cmd::to_string(cmd::Command{c}), cmd::reason_name(r.reason));
        const net::Vehicle* after = vehicle(ctx, schedule_selection().target_slot);
        recolour(ctx, month, after != nullptr && ((after->month_mask >> month) & 1U) == 0);
        return Step::keep;
    }

private:
    // Button m green (on) or back to grey; the hit table holds the twelve boxes first (absolute, offset (0, 0)).
    void recolour(WindowContext& ctx, int m, bool on) const {
        if (hit_tables().empty() || hit_tables().front().size() <= static_cast<std::size_t>(m)) {
            return;
        }
        const ui::HitEntry& e = hit_tables().front()[static_cast<std::size_t>(m)];
        if (e.kind == ui::kHitEnd) {
            return;
        }
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        const bool hovered = desk.hover().suspend(desk.canvas());
        mark_box(ctx, {e.x1, e.y1, e.x2 - e.x1 + 1, e.y2 - e.y1 + 1}, on);
        desk.hover().resume(desk.canvas(), hovered);
    }
};

// Window 23 FAHRPLAN (36bd:0004): the A4.FMT window, then 36bd:00c2 prints the 24 hours "HH:00" in 4 rows of 6
// (ASC16L, 0xBB, transparent) at (X + 16 + 58 i, Y + 31 + 20 j); the hit grid DS:0x470C (kind 10, 6 x 4 cells of
// 56 x 18 with 2-pixel gaps from (X + 8, Y + 30), flags 0x0B = inverting hover) reports 0x100 + hour. A choice is
// SETZEN (one row) or ALLE SET (from the first visible row) as a schedule_stop command; Esc cancels (the original
// returns 100).
constexpr std::int32_t kHourKind = 10;  // ids 0x100 + hour
constexpr std::uint16_t kHourHover = 0x0B;

class HoursWindow final : public GameWindow {
public:
    Step open(WindowContext& ctx) override {
        try {
            draw_fmt(ctx, kHoursWindow, kChooserAt);
        } catch (const std::exception& e) {
            OA4_LOG_ERROR("app", "schedule: A4.FMT window 23 not drawn ({})", e.what());
            return Step::close;
        }
        if (const formats::BitmapFont* f16 = ctx.desktop().resources().fonts.asc16l) {
            ui::Canvas& canvas = ctx.desktop().canvas();
            const ui::CursorPause pause(ctx.desktop());
            for (int h = 0; h < 24; ++h) {
                // 2965:1c7d puts the glyph rows 2 below y.
                ui::draw_text16(canvas, *f16, std::format("{:02}:00", h), kChooserAt.x + 16 + 58 * (h % 6),
                                kChooserAt.y + 31 + 20 * (h / 6) + 2, ui::colour::black);
            }
        }
        ui::HitEntry e;
        e.kind = kHourKind;
        e.columns = 6;
        e.cell_w = 56;
        e.gap_x = 2;
        e.rows = 4;
        e.cell_h = 18;
        e.gap_y = 2;
        e.x0 = kChooserAt.x + 8;
        e.y0 = kChooserAt.y + 30;
        e.flags = kHourHover;
        add_hit_table({e, ui::HitEntry{}});
        return Step::keep;
    }

    Step on_event(WindowContext& ctx, std::uint16_t code) override {
        const int hour = code - (kHourKind + 246);
        if (hour < 0 || hour >= 24) {
            return Step::keep;
        }
        ScheduleSelection& sel = schedule_selection();
        if (sel.target_slot >= 0) {
            (void)issue_stop(ctx, sel.target_slot, sel.edit, sel.edit_row, hour);
            sel.changed = true;
        }
        return Step::close;
    }
};

}  // namespace
}  // namespace oa4::app::tools

namespace oa4::app::factory {

std::unique_ptr<GameWindow> schedule_tools(const WindowEntry& entry) {
    if (entry.fmt_id == tools::kMonthsWindow) {
        return std::make_unique<tools::MonthsWindow>();
    }
    if (entry.fmt_id == tools::kHoursWindow) {
        return std::make_unique<tools::HoursWindow>();
    }
    return std::make_unique<tools::ScheduleWindow>(entry);
}

}  // namespace oa4::app::factory
