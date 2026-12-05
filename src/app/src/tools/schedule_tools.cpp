// Schedules (package G3, docs/spec/ui.md 16.4, transport.md 4.6): tools 4 / 9 (windows 34 / 39, 36bd:0178 /
// 36bd:1afe) with the month window 28 (SPEZIAL, 36bd:36a2) and the departure-time chooser 23 (36bd:0004).
//
// The simulation keeps a vehicle's schedule per station (departure nibble, PM and TURN bits of the AS / SB record),
// so the remake's stop list shows every station (bus stop) of the table in record order with this vehicle's setting;
// the original's own stop list (the 6-byte diagram table 5c31:DDBE with platforms, VERLÄNGERN and LÖSCHEN) is UI
// data without a sim command and is not edited here (ui.md 16.4 remake note). Every change is a schedule_set or
// schedule_months command.
#include <algorithm>
#include <array>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../windows/factories.hpp"
#include "oa4/app/session.hpp"
#include "oa4/core/log.hpp"
#include "oa4/render/satellite.hpp"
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
constexpr std::uint16_t kPass = 0x3EE;     // DURCH
constexpr std::uint16_t kTo = 0x3EF;       // NACH
constexpr std::uint16_t kReverse = 0x3F0;  // UMKEHR
constexpr std::uint16_t kDepart = 0x3F1;   // AB
constexpr std::uint16_t kSet = 0x3F2;      // SETZEN
constexpr std::uint16_t kSetAll = 0x3F3;   // ALLE SET
constexpr std::uint16_t kUp = 0x3F4;
constexpr std::uint16_t kDown = 0x3F6;
constexpr std::uint16_t kPlatformUp = 0x3F8;
constexpr std::uint16_t kPlatformDown = 0x3F9;
constexpr std::uint16_t kOneHour = 0x3FA;  // 1 STUNDE
constexpr std::uint16_t kFirstRow = 0x100;

constexpr int kRows = 8;
// The stop rows: 280 x 18 from (40, 205) on the screen, pitch 19 (capture tools/05); cells name, platform, action,
// time, stop length with one-pixel gaps in the window colour.
constexpr render::Point kRowsAt{40, 205};
struct Column {
    std::int32_t dx;
    std::int32_t w;
};
constexpr std::array<Column, 5> kColumns{{{0, 112}, {113, 20}, {134, 17}, {152, 63}, {216, 64}}};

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

constexpr std::int32_t kDefaultStop = 14;  // nibble 14: one-hour stop
constexpr std::int32_t kPassNibble = 15;

// One vehicle's setting at one station (transport.md 4.6 / 4.8).
struct StopSetting {
    std::int32_t departure = kDefaultStop;
    std::int32_t pm = 0;
    std::int32_t turn = 0;
};

[[nodiscard]] bool is_bus(int slot) noexcept {
    return slot >= static_cast<int>(net::kFirstBusSlot);
}
[[nodiscard]] const net::StopTable& table_of(const net::Network& n, int slot) {
    return is_bus(slot) ? n.bus_stops : n.stations;
}
[[nodiscard]] StopSetting setting(const net::Network& n, int slot, std::size_t stop) {
    const net::StopTable& t = table_of(n, slot);
    const auto index = static_cast<unsigned>(is_bus(slot) ? slot - static_cast<int>(net::kFirstBusSlot) : slot);
    const std::uint8_t b = t.byte(stop, net::kStopNibbles + index / 2);
    const auto bit = [&](std::size_t base) { return (t.byte(stop, base + index / 8) >> (index % 8)) & 1U; };
    return {.departure = static_cast<std::int32_t>(index % 2 == 0 ? (b & 0x0FU) : (b >> 4U)),
            .pm = static_cast<std::int32_t>(bit(net::kStopPm)),
            .turn = static_cast<std::int32_t>(bit(net::kStopTurn))};
}
[[nodiscard]] std::vector<int> active_stops(const net::Network& n, int slot) {
    const net::StopTable& t = table_of(n, slot);
    std::vector<int> out;
    for (std::size_t i = 0; i < t.count(); ++i) {
        if (t.active(i)) {
            out.push_back(static_cast<int>(i));
        }
    }
    return out;
}

cmd::Result issue_setting(WindowContext& ctx, int slot, int stop, const StopSetting& s) {
    const cmd::ScheduleSet c{.slot = slot, .stop = stop, .departure = s.departure, .pm = s.pm, .turn = s.turn};
    const cmd::Result r = ctx.issue(c);
    OA4_LOG_INFO("app", "schedule: {} -> {}", cmd::to_string(cmd::Command{c}), cmd::reason_name(r.reason));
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
        add_hit_table({grid_.hit_entry(), rows, ui::HitEntry{}});
        draw_all(ctx);
        return Step::keep;
    }

    Step on_event(WindowContext& ctx, std::uint16_t code) override {
        const net::Network* n = ctx.network();
        if (n == nullptr) {
            return Step::keep;
        }
        ScheduleSelection& sel = schedule_selection();
        const std::vector<int> stops = active_stops(*n, slot());
        if (const std::optional<int> s = grid_.slot_of(code)) {
            if (n->vehicles[static_cast<std::size_t>(*s)].model == 0) {
                return Step::keep;  // an empty slot has no schedule
            }
            slot() = *s;
            sel.first_row = 0;
            sel.row = 0;
            draw_all(ctx);
            return Step::keep;
        }
        if (code >= kFirstRow && code < kFirstRow + kRows) {
            const int row = code - kFirstRow;
            if (sel.first_row + row < static_cast<int>(stops.size())) {
                sel.row = row;
                draw_rows(ctx);
                draw_station(ctx);
            }
            return Step::keep;
        }
        const int index = sel.first_row + sel.row;
        const std::optional<int> stop = index < static_cast<int>(stops.size())
                                            ? std::optional<int>{stops[static_cast<std::size_t>(index)]}
                                            : std::nullopt;
        switch (code) {
            case kSpecial:
                schedule_selection().target_slot = slot();
                ctx.open_window("schedule_months");
                return Step::keep;
            case kSet:
            case kDepart:
            case kSetAll:
                if (stop) {
                    sel.target_slot = slot();
                    sel.stops.clear();
                    if (code == kSetAll) {
                        sel.stops.assign(stops.begin() + sel.first_row, stops.end());
                    } else {
                        sel.stops.push_back(*stop);
                    }
                    ctx.open_window("schedule_hours");
                }
                return Step::keep;
            case kPass:
            case kTo:
            case kReverse:
            case kOneHour:
                if (stop) {
                    StopSetting s = setting(*n, slot(), static_cast<std::size_t>(*stop));
                    apply_action(code, s);
                    issue_setting(ctx, slot(), *stop, s);
                    draw_rows(ctx);
                }
                return Step::keep;
            case kUp:
            case kDown:
                scroll(code == kUp ? -1 : 1, static_cast<int>(stops.size()));
                draw_rows(ctx);
                draw_station(ctx);
                return Step::keep;
            case kName:
            case kExtend:
            case kDelete:
            case kPlatformUp:
            case kPlatformDown:
                // Renaming and the stop-list records (platform, insert, delete) have no sim command (ui.md 16.4).
                OA4_LOG_INFO("app", "schedule: button {:#x} has no command in the remake yet", code);
                return Step::keep;
            default:
                return Step::keep;
        }
    }

    void on_poll(WindowContext& ctx) override {
        ScheduleSelection& sel = schedule_selection();
        if (sel.changed) {
            sel.changed = false;
            draw_rows(ctx);
        }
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

    static void apply_action(std::uint16_t code, StopSetting& s) {
        const auto stop_here = [&s] {
            if (s.departure == kPassNibble) {
                s.departure = kDefaultStop;
                s.pm = 0;
            }
        };
        switch (code) {
            case kPass:  // action 0: no stop
                s = {.departure = kPassNibble, .pm = 0, .turn = 0};
                break;
            case kTo:  // action 1: stop and go on
                stop_here();
                s.turn = 0;
                break;
            case kReverse:  // action 2: stop and reverse
                stop_here();
                s.turn = 1;
                break;
            default:  // 1 STUNDE (action 4): the default one-hour stop
                s.departure = kDefaultStop;
                s.pm = 0;
                break;
        }
    }

    static void scroll(int delta, int count) {
        ScheduleSelection& sel = schedule_selection();
        const int top = std::clamp(sel.first_row + delta, 0, std::max(0, count - 1));
        sel.first_row = top;
        sel.row = std::clamp(sel.row, 0, std::max(0, std::min(kRows, count - top) - 1));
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

    void draw_rows(WindowContext& ctx) const {
        const net::Network* n = ctx.network();
        if (n == nullptr) {
            return;
        }
        ui::Desktop& desk = ctx.desktop();
        const ui::CursorPause pause(desk);
        const bool hovered = desk.hover().suspend(desk.canvas());
        ui::Canvas& canvas = desk.canvas();
        const formats::BitmapFont* f16 = desk.resources().fonts.asc16l;
        const ScheduleSelection& sel = schedule_selection();
        const std::vector<int> stops = active_stops(*n, slot());
        const net::StopTable& table = table_of(*n, slot());
        for (int r = 0; r < kRows; ++r) {
            const std::int32_t y = kRowsAt.y + 19 * r;
            for (const Column& c : kColumns) {
                canvas.box(kRowsAt.x + c.dx, y, kRowsAt.x + c.dx + c.w - 1, y + 17, vcolour::cell);
            }
            const int index = sel.first_row + r;
            if (index >= static_cast<int>(stops.size()) || f16 == nullptr) {
                continue;
            }
            const auto stop = static_cast<std::size_t>(stops[static_cast<std::size_t>(index)]);
            const StopSetting s = setting(*n, slot(), stop);
            std::string name = stop_name(table, stop);
            if (name.empty()) {
                name = std::format("{:02}", stop);
            }
            name.resize(std::min<std::size_t>(name.size(), 13));
            ui::draw_text16(canvas, *f16, name, kRowsAt.x + 7, y + 2, ui::colour::black);
            // Action icon (the pictogram pairs of the DURCH / NACH / UMKEHR / AB buttons).
            const int action = s.departure == kPassNibble ? 0 : (s.turn != 0 ? 2 : (s.departure < 12 ? 3 : 1));
            const std::string icon{static_cast<char>(0x80 + 2 * action), static_cast<char>(0x81 + 2 * action)};
            ui::draw_text16(canvas, *f16, icon, kRowsAt.x + kColumns[2].dx, y + 2, ui::colour::black);
            if (s.departure < 12) {
                ui::draw_text16(canvas, *f16, std::format("{:02}:00", s.pm * 12 + s.departure),
                                kRowsAt.x + kColumns[3].dx + 8, y + 2, ui::colour::black);
                ui::draw_text16(canvas, *f16, ui_text(ctx, "AB", "DP"), kRowsAt.x + kColumns[4].dx + 8, y + 2,
                                ui::colour::black);
            } else if (s.departure == kDefaultStop) {
                ui::draw_text16(canvas, *f16, ui_text(ctx, "1ST", "1HR"), kRowsAt.x + kColumns[4].dx + 8, y + 2,
                                ui::colour::black);
            }
        }
        if (sel.first_row + sel.row < static_cast<int>(stops.size())) {
            mark_box(ctx, {kRowsAt.x, kRowsAt.y + 19 * sel.row, 280, 18}, true);
        }
        desk.hover().resume(desk.canvas(), hovered);
    }

    // BAHNHOF / HALTESTELLE statistics of the selected stop (transport.md 4.6: passengers = stat 6 x 10, freight =
    // stat 10 x 2, rank = 1 + stations with more revenue, stat 8).
    void draw_station(WindowContext& ctx) const {
        const net::Network* n = ctx.network();
        const formats::BitmapFont* f16 = ctx.desktop().resources().fonts.asc16l;
        if (n == nullptr || f16 == nullptr) {
            return;
        }
        const ScheduleSelection& sel = schedule_selection();
        const std::vector<int> stops = active_stops(*n, slot());
        const net::StopTable& table = table_of(*n, slot());
        ui::Canvas& canvas = ctx.desktop().canvas();
        const std::int32_t name_x = kToolWindowAt.x + 392;
        const std::int32_t name_y = kToolWindowAt.y + 9;
        canvas.box(name_x, name_y + 1, kToolWindowAt.x + 312 + 254, name_y + 18, vcolour::white);
        const int index = sel.first_row + sel.row;
        const bool has = index < static_cast<int>(stops.size());
        const auto stop = has ? static_cast<std::size_t>(stops[static_cast<std::size_t>(index)]) : 0U;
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
// the remake shows 24 hour buttons in two rows (hypothesis). A choice sets departure = hour mod 12 and PM = hour / 12
// for every target stop; Esc cancels (the original returns 100).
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
        const net::Network* n = ctx.network();
        if (n != nullptr && sel.target_slot >= 0) {
            for (const int stop : sel.stops) {
                StopSetting s = setting(*n, sel.target_slot, static_cast<std::size_t>(stop));
                s.departure = hour % 12;
                s.pm = hour / 12;
                issue_setting(ctx, sel.target_slot, stop, s);
            }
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
