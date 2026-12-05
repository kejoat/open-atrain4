// Schedules (package G3, docs/spec/ui.md 16.4, transport.md 4.10): tools 4 / 9 (windows 34 / 39, 36bd:0178 /
// 36bd:1afe) with the month window 28 (SPEZIAL, 36bd:36a2) and the departure-time chooser 23 (36bd:0004).
//
// The stop list is the original's: the route trace of the simulation (transport::stop_list, 3a59:02ea) drives a copy
// of the vehicle through the network and lists the stations it stops at, with platform, arrival hour, departure and
// action. Every button is a sim command: schedule_stop (actions, times, LÖSCHEN, platforms, a station picked on the
// route map, with the rows VERLÄNGERN inserted since the last redraw), schedule_months and vehicle_rename.
#include <algorithm>
#include <array>
#include <cstdlib>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../windows/factories.hpp"
#include "oa4/app/session.hpp"
#include "oa4/app/windows/text_input.hpp"
#include "oa4/core/log.hpp"
#include "oa4/render/satellite.hpp"
#include "oa4/sim/transport/schedule.hpp"
#include "oa4/ui/desktop.hpp"
#include "oa4/ui/fmt_window.hpp"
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
constexpr int kMaxTop = 0x14;  // 36bd:0390: the scroll top stays at most 20
// The stop rows: 280 x 18 from (40, 205) on the screen, pitch 19 (capture tools/05); cells name, platform, action,
// time, stop length with one-pixel gaps in the window colour.
constexpr render::Point kRowsAt{40, 205};
struct Column {
    std::int32_t dx;
    std::int32_t w;
};
constexpr std::array<Column, 5> kColumns{{{0, 112}, {113, 20}, {134, 17}, {152, 63}, {216, 64}}};
// The route map of 36bd:28de / 2e6a: 255 x 121 pixels at (0x148, 0xEB), two pixels per map column, y + 6 = map row.
constexpr render::Rect kRouteMapRect{0x148, 0xEB, 0xFF, 0x79};
// Name button text_input position (36bd:0911).
constexpr render::Point kNameInputAt{120, 143};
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
// The camera of the station picture: top-left cell (x - 13, y - level - 25) of the station's anchor.
constexpr int kCameraDx = 13;
constexpr int kCameraDy = 25;

[[nodiscard]] bool is_bus(int slot) noexcept {
    return slot >= static_cast<int>(net::kFirstBusSlot);
}
[[nodiscard]] const net::StopTable& table_of(const net::Network& n, int slot) {
    return is_bus(slot) ? n.bus_stops : n.stations;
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
        grid_.at = {kToolWindowAt.x + 8, kToolWindowAt.y + 32};  // P 2 / 3 at (8, 32): cells from (8, 54)
        set_wheel_codes(kUp, kDown);                             // the stop list
    }

    Step open(WindowContext& ctx) override {
        OA4_LOG_SCOPE("ScheduleWindow::open", "window={}", fmt_id_);
        const net::Network* n = ctx.network();
        if (n == nullptr || !pick_vehicle(*n)) {
            // Capture notes (INDEX tools): the bus schedule opens nothing without buses.
            OA4_LOG_INFO("app", "schedule window {}: no {} bought, nothing opens", fmt_id_, bus_ ? "bus" : "train");
            return Step::close;
        }
        try {
            draw_fmt(ctx, fmt_id_, kToolWindowAt, 1);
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
        rows.x0 = kRowsAt.x;
        rows.y0 = kRowsAt.y;
        ui::HitEntry map;
        map.kind = ui::kHitAbsolute;
        map.id = kRouteMap;
        map.x1 = kRouteMapRect.x;
        map.y1 = kRouteMapRect.y;
        map.x2 = kRouteMapRect.x + kRouteMapRect.w - 1;
        map.y2 = kRouteMapRect.y + kRouteMapRect.h - 1;
        add_hit_table({grid_.hit_entry(), rows, map, ui::HitEntry{}});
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
            if (n->vehicles[static_cast<std::size_t>(*s)].model == 0) {
                return Step::keep;  // an empty slot has no schedule
            }
            slot() = *s;
            sel.first_row = 0;
            sel.row = 0;
            sel.extend = 0xFFFFFFFFU;
            refresh(ctx);
            draw_all(ctx);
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
    [[nodiscard]] int& slot() const noexcept {
        return bus_ ? schedule_selection().bus_slot : schedule_selection().slot;
    }

    // The vehicle shown: the last one, or the first bought slot. False when the class has none.
    bool pick_vehicle(const net::Network& n) {
        if (n.vehicles[static_cast<std::size_t>(slot())].model != 0 && is_bus(slot()) == bus_) {
            return true;
        }
        for (int i = 0; i < grid_.slots(); ++i) {
            if (n.vehicles[static_cast<std::size_t>(grid_.first_slot() + i)].model != 0) {
                slot() = grid_.first_slot() + i;
                schedule_selection().first_row = 0;
                schedule_selection().row = 0;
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
        const int px = (m.x - kRouteMapRect.x) / 2;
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

    // PASSAGIERE / GÜTER box (8, 106), the name button (106, 106) and the TYP / KM/H / ST rows of P 6.
    void draw_vehicle(WindowContext& ctx) const {
        const net::Vehicle* v = vehicle(ctx, slot());
        ui::Canvas& canvas = ctx.desktop().canvas();
        const formats::BitmapFont* f16 = ctx.desktop().resources().fonts.asc16l;
        const render::Rect name{kToolWindowAt.x + 106, kToolWindowAt.y + 106, 198, 20};
        canvas.box(name.x + 1, name.y + 1, name.x + name.w - 2, name.y + name.h - 2, vcolour::cell);
        const VehicleTexts& texts = ctx.vehicle_texts();
        if (f16 != nullptr && v != nullptr) {
            ui::draw_text16(canvas, *f16, vehicle_name(*v), name.x + 25, name.y + 4, ui::colour::black);
            if (texts.loaded()) {
                const bool freight = v->model >= 33 && v->model <= 42;
                std::string s = texts.label[freight ? 4 : 3];
                while (!s.empty() && (s.back() == ':' || s.back() == ' ')) {
                    s.pop_back();
                }
                const render::Rect b{kToolWindowAt.x + 8, kToolWindowAt.y + 106, 99, 20};
                canvas.box(b.x + 1, b.y + 1, b.x + b.w - 2, b.y + b.h - 2, vcolour::white);
                const std::int32_t off = ui::FmtRenderer::centred_text_offset(b.w, s.size());
                ui::draw_text16(canvas, *f16, s, b.x + off + 1, b.y + 4, vcolour::cell);
            }
        }
        draw_vehicle_info(ctx, v, kToolWindowAt.x + 8, kToolWindowAt.y + 134, -1);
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
        for (int r = 0; r < kRows; ++r) {
            const std::int32_t y = kRowsAt.y + 19 * r;
            for (const Column& c : kColumns) {
                canvas.box(kRowsAt.x + c.dx, y, kRowsAt.x + c.dx + c.w - 1, y + 17, vcolour::cell);
            }
            const int index = sel.first_row + r;
            if (index >= static_cast<int>(net::kStopRows) || f16 == nullptr || n == nullptr) {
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
            name.resize(std::min<std::size_t>(name.size(), 13));
            const auto text = [&](const std::string& s, const Column& c, std::int32_t dx) {
                ui::draw_text16(canvas, *f16, s, kRowsAt.x + c.dx + dx, y + 2, ui::colour::black);
            };
            text(name, kColumns[0], 7);
            text(std::to_string(row.platform + 1), kColumns[1], 6);
            const int action = row.flags == 0 ? 0 : kFlagIcon[row.flags & 15U];
            text(std::string{static_cast<char>(0x80 + 2 * action), static_cast<char>(0x81 + 2 * action)}, kColumns[2],
                 0);
            if (row.flags == 0) {
                text("qq qq", kColumns[3], 8);
                text("qq qq", kColumns[4], 8);
                continue;
            }
            text(row.flags < net::kRowStart ? std::format("{:02}:00", row.hour) : std::string{"--:--"}, kColumns[3], 8);
            text((row.flags & net::kRowHour) == 0 ? std::format("{:02}:00", row.departure) : ui_text(ctx, "1ST", "1HR"),
                 kColumns[4], 8);
        }
        mark_box(ctx, {kRowsAt.x, kRowsAt.y + 19 * sel.row, 280, 18}, true);
        desk.hover().resume(desk.canvas(), hovered);
    }

    // BAHNHOF / HALTESTELLE statistics of the selected row's station (36bd:1748; transport.md 4.6: passengers =
    // stat 6 x 10, freight = stat 10 x 2, rank = 1 + stations with more revenue, stat 8).
    void draw_station(WindowContext& ctx) const {
        const net::Network* n = ctx.network();
        const formats::BitmapFont* f16 = ctx.desktop().resources().fonts.asc16l;
        if (n == nullptr || f16 == nullptr) {
            return;
        }
        const ScheduleSelection& sel = schedule_selection();
        const net::StopTable& table = table_of(*n, slot());
        ui::Canvas& canvas = ctx.desktop().canvas();
        const std::int32_t name_x = kToolWindowAt.x + 392;
        const std::int32_t name_y = kToolWindowAt.y + 9;
        canvas.box(name_x, name_y + 1, kToolWindowAt.x + 312 + 254, name_y + 18, vcolour::white);
        const int index = sel.first_row + sel.row;
        const bool has = index < static_cast<int>(net::kStopRows) &&
                         !list_.rows[static_cast<std::size_t>(index)].empty() &&
                         list_.rows[static_cast<std::size_t>(index)].station < table.count();
        const std::size_t stop = has ? list_.rows[static_cast<std::size_t>(index)].station : 0U;
        if (has) {
            ui::draw_text16(canvas, *f16, stop_name(table, stop), name_x, name_y + 4, ui::colour::black);
        }
        const std::int32_t value_x = kToolWindowAt.x + 556;
        const auto stat = [&](std::size_t k) { return has ? static_cast<std::int32_t>(table.stat(stop, k)) : 0; };
        std::int32_t rank = 1;
        if (has) {
            for (std::size_t i = 0; i < table.count(); ++i) {
                if (table.active(i) && table.stat(i, net::kStatRevenue) > table.stat(stop, net::kStatRevenue)) {
                    ++rank;
                }
            }
        }
        draw_count(ctx, stat(net::kStatPassengers) * 10, value_x, kToolWindowAt.y + 35, 6, !has);
        if (bus_) {
            draw_count(ctx, rank, value_x, kToolWindowAt.y + 54, 6, !has);
        } else {
            draw_count(ctx, stat(net::kStatFreight) * 2, value_x, kToolWindowAt.y + 54, 6, !has);
            draw_count(ctx, rank, value_x, kToolWindowAt.y + 73, 6, !has);
        }
        draw_pictures(ctx, table, has ? std::optional<std::size_t>{stop} : std::nullopt);
    }

    // Station picture, network map and cross (ui.md 16.4). The original draws the station picture only after the
    // mouse has rested for 500 polls of its loop; the remake draws it at once.
    static void draw_pictures(WindowContext& ctx, const net::StopTable& table, std::optional<std::size_t> stop) {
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
            ctx.draw_map_preview(kStationPicture, {sx - kCameraDx, sy - level - kCameraDy}, {0, 0});
        } else {
            fb.fill_rect(kStationPictureEmpty, kStationPictureFill);
        }
        const world::GameTables* tables = ctx.game_tables();
        const GameSession* session = ctx.session();
        if (tables != nullptr && session != nullptr) {
            try {
                const render::SatelliteMap sat(tables->satellite);
                sat.draw_route_map(fb, session->map_data(), kNetworkMapAt);
                if (stop) {
                    // 36bd:2e6a: x = 328 + 2 x; y = 235 + y - 6 for y > 6, else 235 + y.
                    const std::int32_t cx = kNetworkMapAt.x + 2 * sx;
                    const std::int32_t cy = kNetworkMapAt.y + (sy > 6 ? sy - 6 : sy);
                    fb.fill_rect({kNetworkMapAt.x, cy, kCrossRight - kNetworkMapAt.x + 1, 1}, kCrossColour);
                    fb.fill_rect({cx, kNetworkMapAt.y, 1, kCrossBottom - kNetworkMapAt.y + 1}, kCrossColour);
                }
            } catch (const std::exception& e) {
                OA4_LOG_WARN("app", "schedule: network map not drawn ({})", e.what());
            }
        }
        desk.hover().resume(desk.canvas(), hovered);
    }

    bool bus_;
    std::uint32_t fmt_id_;
    VehicleGrid grid_;
    net::StopList list_{};
    std::optional<std::string> pending_name_;
};

// Window 28 SPEZIAL: twelve month buttons, green = FÄHRT (runs), grey = NICHT (AT 0x23 mask bit m - 1 set).
constexpr render::Point kMonthsAt{152, 166};  // hypothesis: no capture of window 28

class MonthsWindow final : public GameWindow {
public:
    Step open(WindowContext& ctx) override {
        try {
            draw_fmt(ctx, kMonthsWindow, kMonthsAt);
        } catch (const std::exception& e) {
            OA4_LOG_ERROR("app", "schedule: A4.FMT window 28 not drawn ({})", e.what());
            return Step::close;
        }
        draw_marks(ctx);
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
        draw_marks(ctx);
        return Step::keep;
    }

private:
    void draw_marks(WindowContext& ctx) const {
        if (hit_tables().empty()) {
            return;
        }
        const ui::HitTable& t = hit_tables().front();
        const net::Vehicle* v = vehicle(ctx, schedule_selection().target_slot);
        const std::uint16_t mask = v != nullptr ? v->month_mask : 0;
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        const bool hovered = desk.hover().suspend(desk.canvas());
        for (std::size_t i = 0; i < 12 && i < t.size(); ++i) {
            const ui::HitEntry& e = t[i];
            if (e.kind == ui::kHitEnd) {
                break;
            }
            const render::Rect b{e.x1, e.y1, e.x2 - e.x1 + 1, e.y2 - e.y1 + 1};  // absolute: hit offset (0, 0)
            mark_box(ctx, b, ((mask >> i) & 1U) == 0);
        }
        desk.hover().resume(desk.canvas(), hovered);
    }
};

// Window 23 FAHRPLAN: the departure-time chooser (36bd:0004). Its content is drawn by code that is not traced yet;
// the remake shows 24 hour buttons in two rows (hypothesis). A choice is SETZEN (one row) or ALLE SET (from the first
// visible row) as a schedule_stop command; Esc cancels (the original returns 100).
constexpr render::Point kHoursAt{124, 166};
constexpr std::int32_t kHourKind = 10;  // ids 0x100 + hour

class HoursWindow final : public GameWindow {
public:
    Step open(WindowContext& ctx) override {
        try {
            draw_fmt(ctx, kHoursWindow, kHoursAt);
        } catch (const std::exception& e) {
            OA4_LOG_ERROR("app", "schedule: A4.FMT window 23 not drawn ({})", e.what());
            return Step::close;
        }
        ui::Canvas& canvas = ctx.desktop().canvas();
        const formats::BitmapFont* f16 = ctx.desktop().resources().fonts.asc16l;
        const ui::CursorPause pause(ctx.desktop());
        for (int h = 0; h < 24; ++h) {
            const render::Rect b = cell(h);
            canvas.box(b.x + 1, b.y + 1, b.x + b.w - 2, b.y + b.h - 2, vcolour::cell);
            canvas.outline(b.x, b.y, b.x + b.w - 1, b.y + b.h - 1, vcolour::cell);
            if (f16 != nullptr) {
                ui::draw_text16(canvas, *f16, std::format("{:02}", h), b.x + 5, b.y + 3, ui::colour::black);
            }
        }
        ui::HitEntry e;
        e.kind = kHourKind;
        e.columns = 12;
        e.cell_w = 26;
        e.gap_x = 2;
        e.rows = 2;
        e.cell_h = 20;
        e.gap_y = 8;
        e.x0 = cell(0).x;
        e.y0 = cell(0).y;
        e.flags = ui::kFlagHoverGrey;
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

private:
    [[nodiscard]] static render::Rect cell(int h) noexcept {
        return {kHoursAt.x + 12 + 28 * (h % 12), kHoursAt.y + 40 + 28 * (h / 12), 26, 20};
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
