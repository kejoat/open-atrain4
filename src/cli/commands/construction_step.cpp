// construction-step: runs construction commands (track drag, station / bus-stop tool, station stage) on raw state
// images read from stdin and writes the changed state and a result log to stdout. It is the remake's side of the
// local oracle comparison (docs/spec/transport.md 3.8.2c / 3.8.4c): a script runs the original routine in an emulator
// on the same state and compares both. The tool itself holds no game data; the caller sends the tables (a DGROUP
// image) and the state. Binary protocol, little-endian:
//
//   'T' u8[65536] DGROUP, u8[17] station name template, u8[17] bus-stop name template   (tables; once, before ops)
//   'O' i32 cash, i16 view level, i16 tunnel view level, i16 tool variant (5c31:DE6A), u16 drag cells (5c31:DE86),
//       state image (kStateBytes, layout below), u8 op, i16[6] parameters                 -> response
//   'Q'                                                                                 (quit)
//   response: u32 length, i16 tool variant, u16 drag cells, state image, u16 n, n x (u8 kind, i32 a, i32 b)
//
// State image: MB, MR, MH, MA, DB, DR, DC (the files' layouts), AP, PB, AS, SB, AT (the far-segment buffers), the city
// block nibbles 6a1a:4818, 6a1a:4A18 and 6a1a:4918 (256 bytes each). Ops and parameters:
//   1 drag:    tool (TrackTool), remove, x, ys, dir, steps
//   2 station: bus, type, remove, x, ys
//   3 stage:   station, expand
//   4 slope:   road, variant (1..4), remove, x, ys
//   5 probe:   helper (1 cell_free, 2 land_price, 3 land_class_price), x, y, level or a, w | h << 8 or b, flags
// Log entries: 1 message (a, b), 2 affordability test (amount), 3 booking (category, amount), 4 status code (code),
// 5 stage result (result), 6 probe value (value).
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <span>
#include <string>
#include <vector>

#include "command.hpp"
#include "oa4/core/log.hpp"
#include "oa4/sim/game_state.hpp"
#include "oa4/sim/transport/construction.hpp"
#include "oa4/sim/transport/network.hpp"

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

enum class Op : std::uint8_t { drag = 1, station = 2, stage = 3, slope = 4, probe = 5 };
enum class Entry : std::uint8_t { message = 1, afford = 2, booking = 3, code = 4, stage = 5, probe = 6 };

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

int run(const oa4::cli::Context& /*ctx*/) {
#ifdef _WIN32
    (void)_setmode(_fileno(stdin), _O_BINARY);
    (void)_setmode(_fileno(stdout), _O_BINARY);
#endif
    tr::Network net;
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
            tables = true;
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
