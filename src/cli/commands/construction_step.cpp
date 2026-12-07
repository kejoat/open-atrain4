// construction-step: runs construction commands (track drag, station / bus-stop tool, station stage) on raw state
// images read from stdin and writes the changed state and a result log to stdout. It is the remake's side of the
// local oracle comparison (docs/spec/transport.md 3.8.2c / 3.8.4c): a script runs the original routine in an emulator
// on the same state and compares both. The tool itself holds no game data; the caller sends the tables (a DGROUP
// image) and the state. Binary protocol, little-endian:
//
//   'T' u8[65536] DGROUP, u8[17] station name template, u8[17] bus-stop name template   (tables; once, before ops)
//   'O' i32 cash, i16 view level, i16 tunnel view level, i16 tool variant (5c31:DE6A), u16 drag cells (5c31:DE86),
//       state image (kStateBytes, layout below), u8 op, i16[6] parameters                 -> response
//   'C' i32 cash, i32 land assets (DS:0x1180), i32 construction sum (DS:0x1374), i16 view level, u16 airport
//       (DS:0x16A0), u16 ports (DS:0x16A2), i16 tool area w, h (6a1a:4B3C / 5D96), state image, subsidiary image,
//       u8 op, i16[8] parameters                                                        -> city response
//   'S' i32 cash, i16 weekday, hour, sub-tick, i16[24] Super Project words (DS:0x1C02..0x1C30), state image, u8 op,
//       i16[6] parameters                                                              -> project response
//   'Q'                                                                                 (quit)
//   response: u32 length, i16 tool variant, u16 drag cells, state image, u16 n, n x (u8 kind, i32 a, i32 b)
//   city response: u32 length, the 'C' header values (without the view level), state image, subsidiary image, log
//
// State image: MB, MR, MH, MA, DB, DR, DC (the files' layouts), AP, PB, AS, SB, AT (the far-segment buffers), the city
// block nibbles 6a1a:4818, 6a1a:4A18 and 6a1a:4918 (256 bytes each). Ops and parameters:
//   1 drag:    tool (TrackTool), remove, x, ys, dir, steps
//   2 station: bus, type, remove, x, ys
//   3 stage:   station, expand
//   4 slope:   road, variant (1..4), remove, x, ys, connect (remake extra auto-connect, 3.8.3a; 0 = original)
//   5 probe:   helper (1 cell_free, 2 land_price, 3 land_class_price), x, y, level or a, w | h << 8 or b, flags
//   6 building ('C'): tool, variant, group, storeys, remove, x, ys     (transport.md 3.8.5)
//   7 land ('C'):     sell, x0, ys0, x1, ys1
//   8 schedule:  edit (0 = stop list only, 1 + StopEdit), slot, row, value, hour, sub-tick (transport.md 4.10)
//   project response: u32 length, i32 cash, i16[24] words, state image, log
// Project ops (super-projects.md 4-7; the commands of execute.cpp where one exists):
//   1 pick:   project, flag, x (P; -1 = direction only), y          2 accept: project
//   3 step:   project (the build step on the stored H, L; log 4 = result)
//   4 tick:   main-loop steps 14 / 15 at the header's weekday, hour and sub-tick (log 4 = finished project or -1)
//   5 guard:  x, y, level (log 6 = 1 refused)                        6 open: project (log 7 = news)
//   7 line:   project, flag, x, y: pick, ACCEPT, build steps until the edge (or 4 refusals in a row), completion
//             (log 4 = steps, last step result)
//   8 cursor: flag, u, w: the reduced-map pick of a cursor (log 6 = x | y << 8, -1 outside)
// Subsidiary image: u16 count[21], u8 x[512], u8 y[512], u16 counter[512], u16 last[512].
// Log entries: 1 message (a, b), 2 affordability test (amount), 3 booking (category, amount), 4 status code (code),
// 5 stage result (result), 6 probe value (value), 7 news (id), 8 effect (kind, x | y << 8 | (dir & 0xFF) << 16),
// 9 stop row (station | flags << 8 | hour << 16 | departure << 24, platform | dir << 8 | row << 16).
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <span>
#include <string>
#include <vector>

#include "command.hpp"
#include "oa4/core/log.hpp"
#include "oa4/sim/city/buildings.hpp"
#include "oa4/sim/city/state.hpp"
#include "oa4/sim/commands/execute.hpp"
#include "oa4/sim/game_state.hpp"
#include "oa4/sim/transport/construction.hpp"
#include "oa4/sim/transport/network.hpp"
#include "oa4/sim/transport/schedule.hpp"
#include "oa4/sim/transport/super_project.hpp"

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace {

namespace tr = oa4::sim::transport;

constexpr std::size_t kDgroupBytes = 65536;
constexpr std::size_t kTemplateBytes = 17;

struct Part {
    const char* name;
    std::size_t size;
};
constexpr std::array<Part, 15> kParts{{{"MB", 16384},
                                       {"MR", 32768},
                                       {"MH", 16384},
                                       {"MA", 16384},
                                       {"DB", 8192},
                                       {"DR", 12288},
                                       {"DC", 3072},
                                       {"AP", 700},
                                       {"PB", 3450},
                                       {"AS", 3600},
                                       {"SB", 2080},
                                       {"AT", 3328},
                                       {"city A", 256},
                                       {"city B", 256},
                                       {"city C", 256}}};

constexpr std::size_t state_bytes() {
    std::size_t n = 0;
    for (const Part& p : kParts) {
        n += p.size;
    }
    return n;
}
constexpr std::size_t kStateBytes = state_bytes();

enum class Op : std::uint8_t {
    drag = 1,
    station = 2,
    stage = 3,
    slope = 4,
    probe = 5,
    building = 6,
    land = 7,
    schedule = 8
};
enum class Entry : std::uint8_t {
    message = 1,
    afford = 2,
    booking = 3,
    code = 4,
    stage = 5,
    probe = 6,
    news = 7,
    effect = 8,
    stop_row = 9
};
constexpr std::size_t kSubsidiaryBytes = 2 * 21 + 512 + 512 + 2 * 512 + 2 * 512;

bool read_exact(std::span<std::uint8_t> out) {
    return std::fread(out.data(), 1, out.size(), stdin) == out.size();
}

class Reader {
public:
    explicit Reader(std::span<const std::uint8_t> b) : b_(b) {}
    std::int32_t i16() {
        const auto v = static_cast<std::int16_t>(b_[at_] | (b_[at_ + 1] << 8U));
        at_ += 2;
        return v;
    }
    std::int32_t i32() {
        const auto v = static_cast<std::int32_t>(
            static_cast<std::uint32_t>(b_[at_]) | (static_cast<std::uint32_t>(b_[at_ + 1]) << 8U) |
            (static_cast<std::uint32_t>(b_[at_ + 2]) << 16U) | (static_cast<std::uint32_t>(b_[at_ + 3]) << 24U));
        at_ += 4;
        return v;
    }
    std::span<const std::uint8_t> take(std::size_t n) {
        const auto s = b_.subspan(at_, n);
        at_ += n;
        return s;
    }

private:
    std::span<const std::uint8_t> b_;
    std::size_t at_ = 0;
};

class Writer {
public:
    void u8(std::uint8_t v) { b_.push_back(v); }
    void i16(std::int32_t v) {
        const auto u = static_cast<std::uint32_t>(v);
        b_.push_back(static_cast<std::uint8_t>(u & 0xFFU));
        b_.push_back(static_cast<std::uint8_t>((u >> 8U) & 0xFFU));
    }
    void i32(std::int32_t v) {
        const auto u = static_cast<std::uint32_t>(v);
        for (unsigned k = 0; k < 4; ++k) {
            b_.push_back(static_cast<std::uint8_t>((u >> (8U * k)) & 0xFFU));
        }
    }
    void bytes(std::span<const std::uint8_t> s) { b_.insert(b_.end(), s.begin(), s.end()); }
    void words(std::span<const std::uint16_t> s) {
        for (const std::uint16_t w : s) {
            i16(w);
        }
    }
    [[nodiscard]] const std::vector<std::uint8_t>& data() const { return b_; }

private:
    std::vector<std::uint8_t> b_;
};

struct Log {
    Writer w;
    std::uint16_t n = 0;
    void add(Entry kind, std::int32_t a, std::int32_t b = 0) {
        w.u8(static_cast<std::uint8_t>(kind));
        w.i32(a);
        w.i32(b);
        ++n;
    }
};

std::string text_of(std::span<const std::uint8_t> b) {
    std::string s;
    for (const std::uint8_t c : b) {
        if (c == 0) {
            break;
        }
        s.push_back(static_cast<char>(c));
    }
    return s;
}

bool load_state(tr::Network& net, std::span<const std::uint8_t> image) {
    Reader r(image);
    const auto mb = r.take(kParts[0].size);
    const auto mr = r.take(kParts[1].size);
    const auto mh = r.take(kParts[2].size);
    const auto ma = r.take(kParts[3].size);
    const auto db = r.take(kParts[4].size);
    const auto dr = r.take(kParts[5].size);
    const auto dc = r.take(kParts[6].size);
    const auto ap = r.take(kParts[7].size);
    const auto pb = r.take(kParts[8].size);
    const auto as = r.take(kParts[9].size);
    const auto sb = r.take(kParts[10].size);
    const auto at = r.take(kParts[11].size);
    const auto ca = r.take(kParts[12].size);
    const auto cb = r.take(kParts[13].size);
    const auto cc = r.take(kParts[14].size);
    if (!net.map.load_raw(mb, mr, mh, ma, db, dr, dc) || !net.load_records(at, as, sb, ap, pb)) {
        return false;
    }
    std::ranges::copy(ca, net.city.a.begin());
    std::ranges::copy(cb, net.city.b.begin());
    std::ranges::copy(cc, net.city.c.begin());
    return true;
}

void save_state(const tr::Network& net, Writer& w) {
    w.bytes(net.map.mb);
    w.words(net.map.mr);
    w.bytes(net.map.mh);
    w.bytes(net.map.ma);
    w.bytes(net.map.db);
    w.bytes(net.map.dr);
    w.words(net.map.dc);
    w.bytes(net.ap);
    w.bytes(net.pb);
    w.bytes(net.stations.raw());
    w.bytes(net.bus_stops.raw());
    w.bytes(net.at_bytes());
    w.bytes(net.city.a);
    w.bytes(net.city.b);
    w.bytes(net.city.c);
}

void run_drag(tr::Network& net, oa4::sim::GameState& state, Reader& p, int view, int tunnel, Log& log) {
    tr::DragRequest req;
    req.tool = static_cast<tr::TrackTool>(p.i16());
    req.remove = p.i16() != 0;
    req.x = p.i16();
    req.ys = p.i16();
    req.dir = p.i16();
    req.steps = p.i16();
    req.view_level = view;
    req.tunnel_level = tunnel;
    const tr::DragResult r = tr::track_drag(net, state, req, false, true);
    if (!r.refusal.none()) {
        log.add(Entry::message, r.refusal.a, r.refusal.b);
        return;
    }
    if (r.refused_cash) {
        log.add(Entry::afford, r.price.shown());
        return;
    }
    for (int k = 0; k < r.visited; ++k) {  // the original tests at the top of every cell
        log.add(Entry::afford, r.price.shown());
    }
    for (const tr::Message& m : r.messages) {
        log.add(Entry::message, m.a, m.b);
    }
    if (r.built != 0) {
        log.add(Entry::booking, static_cast<std::int32_t>(tr::track_category(req.tool)), r.booked);
    }
}

void run_station(tr::Network& net, oa4::sim::GameState& state, Reader& p, int view, Log& log) {
    tr::StationRequest req;
    req.bus = p.i16() != 0;
    req.type = p.i16();
    req.remove = p.i16() != 0;
    req.x = p.i16();
    req.ys = p.i16();
    req.view_level = view;
    const tr::StationResult r = tr::station_tool(net, state, req, false, true);
    log.add(Entry::code, r.code);
    if (r.code != 0) {
        return;
    }
    log.add(Entry::afford, (r.price + r.land) / 4);
    if (r.refused_cash) {
        return;
    }
    if (r.message == tr::Message{.a = 0x23, .b = 0xD1}) {
        log.add(Entry::message, r.message.a, r.message.b);
        return;
    }
    log.add(Entry::booking, req.bus ? 1 : 0, r.booked);
    if (!r.message.none()) {
        log.add(Entry::message, r.message.a, r.message.b);
    }
}

void run_slope(tr::Network& net, oa4::sim::GameState& state, Reader& p, int view, Log& log) {
    tr::SlopeRequest req;
    req.road = p.i16() != 0;
    req.variant = p.i16();
    req.remove = p.i16() != 0;
    req.x = p.i16();
    req.ys = p.i16();
    req.connect = p.i16() != 0;  // remake extra (3.8.3a); the oracle sends 0 for the original's click
    req.view_level = view;
    const tr::SlopeResult r = tr::slope_tool(net, state, req, false, true);
    if (!r.refusal.none()) {
        log.add(Entry::message, r.refusal.a, r.refusal.b);
        return;
    }
    log.add(Entry::afford, tr::slope_afford_amount(r.price.shown()));
    if (!r.refused_cash) {
        log.add(Entry::booking, req.road ? 1 : 0, r.booked);
    }
}

// The land helpers alone (2142:079e, 2142:0b6c, 2142:0a06), for the map-edge cases of the oracle.
void run_probe(const tr::Network& net, Reader& p, int view, Log& log) {
    const int fn = p.i16();
    const int x = p.i16();
    const int y = p.i16();
    const int a = p.i16();
    const int b = p.i16();
    const int flags = p.i16();
    std::int32_t v = 0;
    if (fn == 1) {
        v = tr::cell_free(net, x, y, a, b & 0xFF, (b >> 8) & 0xFF, static_cast<unsigned>(flags), view);
    } else if (fn == 2) {
        v = tr::land_price(net, x, y, a, b);
    } else {
        v = tr::land_class_price(net, x, y);
    }
    log.add(Entry::probe, v);
}

void run_stage(tr::Network& net, oa4::sim::GameState& state, Reader& p, int view, Log& log) {
    const auto st = static_cast<std::size_t>(p.i16());
    const bool expand = p.i16() != 0;
    const std::int32_t price =
        expand ? tr::station_expand_price(net, st, tr::station_land(net, st)) : tr::station_reduce_price(net, st);
    log.add(Entry::afford, price / 4);
    const tr::ActionResult r = tr::apply_station_stage(net, state, st, expand, view, false);
    if (r.refusal == tr::Refusal::catalogue_full) {
        log.add(Entry::message, 0x23, 0xD1);
    }
    if (r.refusal == tr::Refusal::none) {
        log.add(Entry::booking, 0, r.amount);
    }
    log.add(Entry::stage, r.refusal == tr::Refusal::none ? 1 : 0);
}

// Stop list (3a59:02ea) or one schedule-window edit followed by the redraw of the list (transport.md 4.10).
void run_schedule(tr::Network& net, Reader& p, Log& log) {
    const int edit = p.i16();
    tr::StopEditRequest req;
    req.slot = static_cast<unsigned>(p.i16());
    req.row = p.i16();
    req.value = p.i16();
    req.hour = p.i16();
    req.sub_tick = p.i16();
    tr::StopList list;
    if (edit == 0) {
        list = tr::stop_list(net, req.slot, req.hour, req.sub_tick);
        if (list.start_lost) {
            net.vehicles[req.slot].diagram_id = 0xFF;
        }
    } else {
        req.edit = static_cast<tr::StopEdit>(edit - 1);
        const tr::StopEditResult r = tr::stop_edit(net, req);
        if (r.refused) {
            log.add(Entry::message, r.message_a, r.message_b);
        }
        list = r.list;
    }
    log.add(Entry::code, list.result, list.error);
    for (std::size_t i = 0; i < list.rows.size(); ++i) {
        const tr::StopRow& r = list.rows[i];
        if (r.empty()) {
            continue;
        }
        log.add(Entry::stop_row,
                static_cast<std::int32_t>(
                    static_cast<std::uint32_t>(r.station) | (static_cast<std::uint32_t>(r.flags) << 8U) |
                    (static_cast<std::uint32_t>(r.hour) << 16U) | (static_cast<std::uint32_t>(r.departure) << 24U)),
                r.platform | (r.dir << 8) | (static_cast<std::int32_t>(i) << 16));
    }
}

void load_subsidiaries(oa4::sim::city::Subsidiaries& subs, Reader& r) {
    for (auto& c : subs.count) {
        c = static_cast<std::uint16_t>(r.i16());
    }
    std::ranges::copy(r.take(512), subs.x.begin());
    std::ranges::copy(r.take(512), subs.y.begin());
    for (auto& c : subs.counter) {
        c = static_cast<std::uint16_t>(r.i16());
    }
    for (auto& c : subs.last) {
        c = static_cast<std::uint16_t>(r.i16());
    }
}

void save_subsidiaries(const oa4::sim::city::Subsidiaries& subs, Writer& w) {
    w.words(subs.count);
    w.bytes(subs.x);
    w.bytes(subs.y);
    w.words(subs.counter);
    w.words(subs.last);
}

void run_building(oa4::sim::city::City& city, oa4::sim::GameState& state, Reader& p, int view, Log& log) {
    namespace ct = oa4::sim::city;
    ct::BuildingRequest req;
    req.tool = p.i16();
    req.variant = p.i16();
    req.group = p.i16();
    req.storeys = p.i16();
    req.remove = p.i16() != 0;
    req.x = p.i16();
    req.ys = p.i16();
    req.view_level = view;
    const ct::BuildingResult r = ct::building_tool(city, state, req, false, true);
    if (r.valid) {
        log.add(Entry::afford, r.build + r.land);
    }
    log.add(Entry::code, r.code);
    if (!r.message.none()) {
        log.add(Entry::message, r.message.a, r.message.b);
    }
    if (r.booked != 0 && req.tool != 15) {
        log.add(Entry::booking, 2, r.booked);
    }
    for (const int n : r.news) {
        log.add(Entry::news, n);
    }
    for (const ct::BuildingEffect& e : r.effects) {
        log.add(Entry::effect, static_cast<std::int32_t>(e.kind),
                (e.x & 0xFF) | ((e.y & 0xFF) << 8) | ((e.dir & 0xFF) << 16));
    }
}

void run_land(oa4::sim::city::City& city, oa4::sim::GameState& state, Reader& p, int view, Log& log) {
    namespace ct = oa4::sim::city;
    ct::LandRequest req;
    req.sell = p.i16() != 0;
    req.x0 = p.i16();
    req.ys0 = p.i16();
    req.x1 = p.i16();
    req.ys1 = p.i16();
    req.view_level = view;
    const ct::LandResult r = ct::land_tool(city, state, req, false, true);
    if (!r.message.none()) {
        log.add(Entry::message, r.message.a, r.message.b);
        return;
    }
    if (!req.sell) {
        log.add(Entry::afford, r.price);
    }
    log.add(Entry::code, r.price);
}

// One 'C' frame: the building or land tool on the state image with the city tables and subsidiaries.
bool run_city(tr::Network& net, oa4::sim::city::City& city, std::vector<std::uint8_t>& frame) {
    constexpr std::size_t kHead = 4 + 4 + 4 + 2 + 2 + 2 + 2 + 2;
    constexpr std::size_t kTail = 1 + 2 * 8;
    frame.assign(kHead + kStateBytes + kSubsidiaryBytes + kTail, 0);
    if (!read_exact(frame)) {
        OA4_LOG_ERROR("cli", "construction-step: city frame cut short");
        return false;
    }
    Reader r(frame);
    oa4::sim::GameState state;
    state.cash = r.i32();
    state.land = r.i32();
    state.expense_misc = r.i32();
    const int view = r.i16();
    city.state.stats.airport = static_cast<std::uint16_t>(r.i16());
    city.state.stats.ports = static_cast<std::uint16_t>(r.i16());
    city.state.tool_area_w = static_cast<std::int16_t>(r.i16());
    city.state.tool_area_h = static_cast<std::int16_t>(r.i16());
    if (!load_state(net, r.take(kStateBytes))) {
        OA4_LOG_ERROR("cli", "construction-step: state image rejected");
        return false;
    }
    load_subsidiaries(city.state.subs, r);
    const auto op = static_cast<Op>(r.take(1)[0]);
    Log log;
    if (op == Op::building) {
        run_building(city, state, r, view, log);
    } else if (op == Op::land) {
        run_land(city, state, r, view, log);
    } else {
        OA4_LOG_ERROR("cli", "construction-step: unknown city op {}", static_cast<int>(op));
        return false;
    }
    Writer out;
    out.i32(oa4::sim::clamp_i32(state.cash));  // vanilla runs: always in range
    out.i32(state.land);
    out.i32(state.expense_misc);
    out.i16(city.state.stats.airport);
    out.i16(city.state.stats.ports);
    out.i16(city.state.tool_area_w);
    out.i16(city.state.tool_area_h);
    save_state(net, out);
    save_subsidiaries(city.state.subs, out);
    out.i16(log.n);
    out.bytes(log.w.data());
    Writer head;
    head.i32(static_cast<std::int32_t>(out.data().size()));
    if (std::fwrite(head.data().data(), 1, head.data().size(), stdout) != head.data().size() ||
        std::fwrite(out.data().data(), 1, out.data().size(), stdout) != out.data().size() || std::fflush(stdout) != 0) {
        OA4_LOG_ERROR("cli", "construction-step: cannot write the response");
        return false;
    }
    return true;
}

void read_projects(oa4::sim::GameState& s, Reader& r) {
    for (oa4::sim::SuperProject& p : s.super_projects) {
        p.state = static_cast<std::int16_t>(r.i16());
        p.flag = static_cast<std::int16_t>(r.i16());
        p.level = static_cast<std::int16_t>(r.i16());
        p.px = static_cast<std::int16_t>(r.i16());
        p.py = static_cast<std::int16_t>(r.i16());
        p.hx = static_cast<std::int16_t>(r.i16());
        p.hy = static_cast<std::int16_t>(r.i16());
        for (std::int16_t& l : p.lines) {
            l = static_cast<std::int16_t>(r.i16());
        }
    }
}

void write_projects(const oa4::sim::GameState& s, Writer& w) {
    for (const oa4::sim::SuperProject& p : s.super_projects) {
        for (const std::int32_t v : {p.state, p.flag, p.level, p.px, p.py, p.hx, p.hy}) {
            w.i16(v);
        }
        for (const std::int16_t l : p.lines) {
            w.i16(l);
        }
    }
}

// Log of a dialog command: messages, the affordability amount and the booking as the original's stubs see them.
void log_command(const oa4::sim::cmd::Result& r, std::int32_t afford, bool afforded, std::int32_t booked, Log& log) {
    if (afforded) {
        log.add(Entry::afford, afford);
    }
    if ((r.message_a != 0 || r.message_b != 0) &&
        r.reason != oa4::sim::cmd::Reason::cannot_afford) {  // shown by the stub
        log.add(Entry::message, r.message_a, r.message_b);
    }
    if (booked != 0 || (r.ok() && afforded)) {
        log.add(Entry::booking, 0, booked);
    }
}

// One 'S' frame: a Super Project op on the state image with the 24 project words.
bool run_project(tr::Network& net, std::vector<std::uint8_t>& frame) {
    namespace cmd = oa4::sim::cmd;
    constexpr std::size_t kHead = 4 + 2 * 3 + 2 * 24;
    constexpr std::size_t kTail = 1 + 2 * 6;
    frame.assign(kHead + kStateBytes + kTail, 0);
    if (!read_exact(frame)) {
        OA4_LOG_ERROR("cli", "construction-step: project frame cut short");
        return false;
    }
    Reader r(frame);
    oa4::sim::GameState state;
    state.cash = r.i32();
    state.weekday = static_cast<std::uint16_t>(r.i16());
    state.hour = static_cast<std::uint16_t>(r.i16());
    state.sub_tick = static_cast<std::uint16_t>(r.i16());
    read_projects(state, r);
    if (!load_state(net, r.take(kStateBytes))) {
        OA4_LOG_ERROR("cli", "construction-step: state image rejected");
        return false;
    }
    const int op = r.take(1)[0];
    std::array<std::int32_t, 6> a{};
    for (std::int32_t& v : a) {
        v = r.i16();
    }
    Log log;
    const oa4::sim::RuleOptions rules{};
    const cmd::Target target{.state = &state, .rules = &rules, .net = &net};
    const auto project = static_cast<std::size_t>(a[0] == 0 ? 0 : 1);
    switch (op) {
        case 1: {
            const cmd::Result res =
                cmd::apply(cmd::SuperProjectPick{.project = a[0], .flag = a[1], .x = a[2], .y = a[3]}, target);
            log_command(res, 0, false, 0, log);
            break;
        }
        case 2: {
            const tr::AcceptPlan plan = tr::project_accept_plan(state, a[0]);
            const std::int64_t cash = state.cash;
            const cmd::Result res = cmd::apply(cmd::SuperProjectStart{.project = a[0]}, target);
            const bool afforded = plan.step == tr::AcceptStep::afford;
            log_command(res, plan.total, afforded, oa4::sim::clamp_i32(cash - state.cash), log);
            if (res.ok() && a[0] == 0) {
                log.add(Entry::news, static_cast<std::int32_t>(tr::kNewsHgvBegins));  // raised by the window redraw
            }
            break;
        }
        case 3: {
            oa4::sim::SuperProject& p = state.super_projects[project];
            int hx = p.hx;
            int hy = p.hy;
            log.add(Entry::code, tr::project_build_step(net, a[0], p.flag, hx, hy, p.level));
            p.hx = static_cast<std::int16_t>(hx);
            p.hy = static_cast<std::int16_t>(hy);
            break;
        }
        case 4:
            log.add(Entry::code, tr::project_tick(net, state));
            break;
        case 5:
            log.add(Entry::probe, tr::project_line_guard(net, state, a[0], a[1], a[2]) ? 1 : 0);
            break;
        case 6: {
            const oa4::sim::SuperProject& p = state.super_projects[project];
            if (a[0] == 0 && (p.state == 1 || p.state == 2)) {
                log.add(Entry::news, static_cast<std::int32_t>(p.state == 1 ? tr::kNewsHgvBegins : tr::kNewsHgvDone));
            }
            break;
        }
        case 7: {
            const cmd::Result pr =
                cmd::apply(cmd::SuperProjectPick{.project = a[0], .flag = a[1], .x = a[2], .y = a[3]}, target);
            log_command(pr, 0, false, 0, log);
            oa4::sim::SuperProject& p = state.super_projects[project];
            if (p.level <= 0) {
                break;
            }
            const tr::AcceptPlan plan = tr::project_accept_plan(state, a[0]);
            const std::int64_t cash = state.cash;
            const cmd::Result ar = cmd::apply(cmd::SuperProjectStart{.project = a[0]}, target);
            log_command(ar, plan.total, plan.step == tr::AcceptStep::afford, oa4::sim::clamp_i32(cash - state.cash),
                        log);
            if (!ar.ok()) {
                break;
            }
            if (a[0] == 0) {
                log.add(Entry::news, static_cast<std::int32_t>(tr::kNewsHgvBegins));
            }
            int steps = 0;
            int stalls = 0;
            int res = 0;
            int hx = p.hx;
            int hy = p.hy;
            while (steps < 400) {
                res = tr::project_build_step(net, a[0], p.flag, hx, hy, p.level);
                ++steps;
                if (res == 1) {
                    break;
                }
                stalls = res < 0 ? stalls + 1 : 0;
                if (stalls > 3) {
                    break;
                }
            }
            p.hx = static_cast<std::int16_t>(hx);
            p.hy = static_cast<std::int16_t>(hy);
            if (res == 1) {
                p.state = 2;
                tr::project_complete(net, a[0], p);
            }
            log.add(Entry::code, steps, res);
            break;
        }
        case 8: {
            const auto c = tr::reduced_pick(a[0], a[1], a[2]);
            log.add(Entry::probe, c ? (c->x | (c->y << 8)) : -1);
            break;
        }
        default:
            OA4_LOG_ERROR("cli", "construction-step: unknown project op {}", op);
            return false;
    }
    Writer out;
    out.i32(oa4::sim::clamp_i32(state.cash));  // vanilla runs: always in range
    write_projects(state, out);
    save_state(net, out);
    out.i16(log.n);
    out.bytes(log.w.data());
    Writer head;
    head.i32(static_cast<std::int32_t>(out.data().size()));
    if (std::fwrite(head.data().data(), 1, head.data().size(), stdout) != head.data().size() ||
        std::fwrite(out.data().data(), 1, out.data().size(), stdout) != out.data().size() || std::fflush(stdout) != 0) {
        OA4_LOG_ERROR("cli", "construction-step: cannot write the response");
        return false;
    }
    return true;
}

int run(const oa4::cli::Context& /*ctx*/) {
#ifdef _WIN32
    (void)_setmode(_fileno(stdin), _O_BINARY);
    (void)_setmode(_fileno(stdout), _O_BINARY);
#endif
    tr::Network net;
    oa4::sim::city::City city(net);
    bool tables = false;
    std::vector<std::uint8_t> frame;
    for (;;) {
        std::array<std::uint8_t, 1> tag{};
        if (!read_exact(tag) || tag[0] == 'Q') {
            return oa4::cli::kExitOk;
        }
        if (tag[0] == 'T') {
            frame.assign(kDgroupBytes + 2 * kTemplateBytes, 0);
            if (!read_exact(frame)) {
                OA4_LOG_ERROR("cli", "construction-step: tables frame cut short");
                return oa4::cli::kExitError;
            }
            net.tables = tr::Tables{};
            net.tables.load(0, std::span<const std::uint8_t>(frame).first(kDgroupBytes));
            net.tables.station_name_template =
                text_of(std::span<const std::uint8_t>(frame).subspan(kDgroupBytes, kTemplateBytes));
            net.tables.stop_name_template =
                text_of(std::span<const std::uint8_t>(frame).subspan(kDgroupBytes + kTemplateBytes, kTemplateBytes));
            city.tables = oa4::sim::city::CityTables{};
            city.tables.load(0, std::span<const std::uint8_t>(frame).first(kDgroupBytes));
            city.init_from_tables();
            tables = true;
            continue;
        }
        if (tag[0] == 'S') {
            if (!tables) {
                OA4_LOG_ERROR("cli", "construction-step: a project frame before the tables frame");
                return oa4::cli::kExitError;
            }
            if (!run_project(net, frame)) {
                return oa4::cli::kExitError;
            }
            continue;
        }
        if (tag[0] == 'C') {
            if (!tables) {
                OA4_LOG_ERROR("cli", "construction-step: a city frame before the tables frame");
                return oa4::cli::kExitError;
            }
            if (!run_city(net, city, frame)) {
                return oa4::cli::kExitError;
            }
            continue;
        }
        if (tag[0] != 'O') {
            OA4_LOG_ERROR("cli", "construction-step: unknown frame tag {:#04x}", tag[0]);
            return oa4::cli::kExitError;
        }
        if (!tables) {
            OA4_LOG_ERROR("cli", "construction-step: an op frame before the tables frame");
            return oa4::cli::kExitError;
        }
        constexpr std::size_t kHead = 4 + 2 + 2 + 2 + 2;
        constexpr std::size_t kTail = 1 + 2 * 6;
        frame.assign(kHead + kStateBytes + kTail, 0);
        if (!read_exact(frame)) {
            OA4_LOG_ERROR("cli", "construction-step: op frame cut short");
            return oa4::cli::kExitError;
        }
        Reader r(frame);
        oa4::sim::GameState state;
        state.cash = r.i32();
        const int view = r.i16();
        const int tunnel = r.i16();
        net.tool_variant = static_cast<std::int16_t>(r.i16());
        net.drag_cells = static_cast<std::uint16_t>(r.i16());
        if (!load_state(net, r.take(kStateBytes))) {
            OA4_LOG_ERROR("cli", "construction-step: state image rejected");
            return oa4::cli::kExitError;
        }
        const auto op = static_cast<Op>(r.take(1)[0]);
        Log log;
        switch (op) {
            case Op::drag:
                run_drag(net, state, r, view, tunnel, log);
                break;
            case Op::station:
                run_station(net, state, r, view, log);
                break;
            case Op::stage:
                run_stage(net, state, r, view, log);
                break;
            case Op::slope:
                run_slope(net, state, r, view, log);
                break;
            case Op::probe:
                run_probe(net, r, view, log);
                break;
            case Op::schedule:
                run_schedule(net, r, log);
                break;
            default:
                OA4_LOG_ERROR("cli", "construction-step: unknown op {}", static_cast<int>(op));
                return oa4::cli::kExitError;
        }
        Writer out;
        out.i16(net.tool_variant);
        out.i16(net.drag_cells);
        save_state(net, out);
        out.i16(log.n);
        out.bytes(log.w.data());
        Writer head;
        head.i32(static_cast<std::int32_t>(out.data().size()));
        if (std::fwrite(head.data().data(), 1, head.data().size(), stdout) != head.data().size() ||
            std::fwrite(out.data().data(), 1, out.data().size(), stdout) != out.data().size() ||
            std::fflush(stdout) != 0) {
            OA4_LOG_ERROR("cli", "construction-step: cannot write the response");
            return oa4::cli::kExitError;
        }
    }
}

const oa4::cli::Registration kRegistration{
    {.name = "construction-step",
     .arguments = "",
     .summary = "run construction commands on state images from stdin (local oracle comparison)",
     .run = &run}};

}  // namespace
