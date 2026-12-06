#pragma once
// Command fuzzing of the map editor (roadmap M9.12): a byte string decodes into a sequence of editor operations on the
// blank template (commands of every family, sim tools in free mode, transactions, rollbacks, undo / redo, dry runs)
// and the document must keep its invariants after every operation:
//   - a refused command changes nothing (journal.hpp: "they change nothing, also on replay");
//   - a dry run changes nothing;
//   - DC equals the recount of MB / MR / DR (map-editor.md 4.2, M9.5);
//   - undo / redo / rollback return to the exact state hashes recorded before;
//   - the state hash is the hash of the files the document would write;
// and at the end: undo of everything gives the template, redo of everything the final state, the journal replays to
// the same state, the written set opens again to the same state, the validator runs (without the raw format-tier
// commands it reports no format errors).
// The unlimited catalogue (M9.16) is fuzzed too: strokes that paint many distinct stacks (beyond 511 the vanilla mode
// refuses with catalogue_full and changes nothing), and switching the option (refused inside a transaction and, while
// more than 511 stacks are in use, when switching off; a successful switch off compacts as one undo step).
// Shared by the seeded Catch2 test (command_fuzz_test.cpp, CI and the sanitizer builds) and the libFuzzer target
// (tests/fuzz/editor_commands_fuzz.cpp). No Catch2 here: a failure is returned as text.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "oa4/editor/catalogue.hpp"
#include "oa4/editor/commands.hpp"
#include "oa4/editor/document.hpp"
#include "oa4/editor/journal.hpp"
#include "oa4/editor/transport_tools.hpp"
#include "oa4/editor/validator.hpp"
#include "oa4/editor/vehicle_tools.hpp"
#include "oa4/sim/transport/network.hpp"

namespace oa4::editor::fuzz {

// Reads the input as a stream of choices; past the end every read is 0 (libFuzzer inputs are short).
class ByteReader {
public:
    explicit ByteReader(std::span<const std::uint8_t> data) : data_(data) {}
    [[nodiscard]] bool done() const noexcept { return pos_ >= data_.size(); }
    std::uint8_t u8() noexcept { return pos_ < data_.size() ? data_[pos_++] : std::uint8_t{0}; }
    // Inclusive range; two bytes so that wide ranges are reachable.
    std::int32_t in(std::int32_t lo, std::int32_t hi) noexcept {
        const auto span = static_cast<std::uint32_t>(hi - lo) + 1U;
        const std::uint32_t low = u8();
        const std::uint32_t v = low | (static_cast<std::uint32_t>(u8()) << 8U);
        return lo + static_cast<std::int32_t>(v % span);
    }
    bool one_in(std::uint32_t n) noexcept { return static_cast<std::uint32_t>(u8()) % n == 0; }
    // An index below n.
    std::size_t pick(std::size_t n) noexcept { return static_cast<std::size_t>(u8()) % n; }

private:
    std::span<const std::uint8_t> data_;
    std::size_t pos_ = 0;
};

struct Options {
    // Raw edits (set_height, set_cell_sprite, set_track_sprite, set_building_state): they may break buildable and
    // format rules on purpose, so the validator check is skipped with them. Portals and raw pieces (format tier, E3)
    // are always on: they must keep the format rules.
    bool raw = true;
    std::size_t max_ops = 64;
    // Full validator run after every n-th operation (it is the slowest check); 0 = only at the end.
    std::size_t validate_every = 0;
    // The document starts with the unlimited catalogue on (M9.16).
    bool unlimited = false;
};

namespace detail {

namespace tr = sim::transport;
namespace sc = sim::cmd;

// Cells of a 40 x 40 square in the middle, so that commands meet each other; sometimes anywhere, sometimes outside.
inline MapCell cell(ByteReader& r) {
    switch (r.u8() % 16) {
        case 0:
            return {r.in(-3, 130), r.in(-3, 130)};
        case 1:
            return {r.in(0, 127), r.in(0, 127)};
        default:
            return {r.in(44, 84), r.in(44, 84)};
    }
}

inline std::int32_t level(ByteReader& r) {
    return r.one_in(8) ? r.in(-1, 16) : r.in(2, 5);
}

inline std::int32_t slot(ByteReader& r) {
    return r.one_in(10) ? r.in(-1, 52) : (r.one_in(2) ? r.in(0, 3) : r.in(30, 33));
}

inline std::string text(ByteReader& r) {
    std::string s;
    const std::int32_t n = r.in(0, 20);
    for (std::int32_t i = 0; i < n; ++i) {
        const std::uint8_t c = r.u8();
        s.push_back(static_cast<char>(r.one_in(4) ? c : 'A' + c % 26));
    }
    return s;
}

inline std::string stack_hex(ByteReader& r) {
    // A few sprites from a small pool so stacks repeat (catalogue reuse) and the catalogue can fill up.
    static constexpr std::uint8_t kPool[] = {0xFF, 0x00, 0x36, 0x34, 0xB0, 0xB1, 0xB8, 0x96, 0x98, 0x01};
    Stack s{};
    s.fill(0xFF);
    s[0] = 0x36;
    s[3] = 0x00;
    const std::int32_t n = r.in(0, 3);
    for (std::int32_t i = 0; i < n; ++i) {
        s[static_cast<std::size_t>(r.in(0, 15))] = kPool[r.pick(std::size(kPool))];
    }
    std::string hex = stack_to_hex(s);
    if (r.one_in(16)) {
        hex.resize(static_cast<std::size_t>(r.in(0, 40)), 'G');  // malformed
    }
    return hex;
}

inline Command sim(const sc::Command& c) {
    return SimCommand{c};
}

// One command of any family; `raw` allows the format-tier edits.
inline Command command(ByteReader& r, const Document& doc, bool raw) {
    const tr::Tables& tables = doc.network().tables;
    const std::size_t kind = r.pick(raw ? 40 : 34);
    switch (kind) {
        case 0:
        case 1: {
            const MapCell a = cell(r);
            MapCell b = a;
            const std::int32_t len = r.in(1, 12);
            switch (r.u8() % 4) {
                case 0:
                    b.x += len;
                    break;
                case 1:
                    b.y += len;
                    break;
                case 2:
                    b.x -= len;
                    break;
                default:
                    b = {a.x + len, a.y + len};
            }
            const auto tool = static_cast<tr::TrackTool>(r.in(0, 6));
            return sim(track_drag_command(tables, tool, r.one_in(4), a, b, level(r)));
        }
        case 2:
            return sim(slope_command(r.one_in(2), r.in(0, 5), r.one_in(4), cell(r), level(r)));
        case 3:
            return sim(station_command(r.one_in(2), r.in(0, 8), r.one_in(4), cell(r), level(r)));
        case 4: {
            const MapCell c = cell(r);
            if (auto s = stage_command(doc.network(), c, level(r), r.one_in(2))) {
                return sim(*s);
            }
            return sim(sc::StationStage{.station = r.in(-1, 60), .expand = r.in(0, 1), .view_level = level(r)});
        }
        case 5:
            return sim(sc::VehicleBuy{.slot = slot(r), .model = r.in(0, 55), .cars = r.in(0, 6)});
        case 6:
            return sim(sc::VehicleSell{.slot = slot(r)});
        case 7: {
            const MapCell c = cell(r);
            return sim(place_command(slot(r), c, vehicle_level(doc.map(), c, std::nullopt)));
        }
        case 8: {
            const MapCell c = cell(r);
            const std::int32_t l = level(r);
            if (auto rm = remove_command(doc.network(), c, l)) {
                return sim(*rm);
            }
            return sim(sc::VehicleRemove{.x = c.x, .y = c.y, .level = l, .bus_tool = r.in(0, 1), .selected = slot(r)});
        }
        case 9: {
            const MapCell c = cell(r);
            if (auto rv = reverse_command(doc.network(), c, level(r))) {
                return sim(*rv);
            }
            return sim(sc::VehicleReverse{.slot = slot(r)});
        }
        case 10:
            return sim(sc::ScheduleSet{
                .slot = slot(r), .stop = r.in(-1, 4), .departure = r.in(0, 16), .pm = r.in(0, 1), .turn = r.in(0, 1)});
        case 11:
            return sim(sc::ScheduleMonths{.slot = slot(r), .mask = r.in(0, 0x1FFF)});
        case 12:
            return sim(sc::ScheduleStop{.slot = slot(r),
                                        .edit = r.in(0, 7),
                                        .row = r.in(-1, 8),
                                        .value = r.in(-1, 24),
                                        .extend = r.one_in(2) ? -1 : r.in(0, 8)});
        case 13: {
            const MapCell c = cell(r);
            const std::int32_t l = level(r);
            return sim(sc::BuildingPlace{.tool = r.in(9, 24),
                                         .variant = r.in(0, 8),
                                         .group = r.in(0, 3),
                                         .storeys = r.in(0, 8),
                                         .x = c.x,
                                         .ys = c.y - 2 * l,
                                         .view_level = l});
        }
        case 14: {
            const MapCell c = cell(r);
            const std::int32_t l = level(r);
            return sim(sc::BuildingRemove{.tool = r.in(9, 24),
                                          .variant = r.in(0, 8),
                                          .group = r.in(0, 3),
                                          .x = c.x,
                                          .ys = c.y - 2 * l,
                                          .view_level = l});
        }
        case 15: {
            const MapCell c = cell(r);
            const std::int32_t l = level(r);
            return sim(sc::Demolish{.x = c.x, .y = c.y, .level = l});
        }
        case 16: {
            const MapCell a = cell(r);
            const MapCell b = cell(r);
            const std::int32_t l = level(r);
            if (r.one_in(2)) {
                return sim(sc::LandBuy{.x0 = a.x, .ys0 = a.y - 2 * l, .x1 = b.x, .ys1 = b.y - 2 * l, .view_level = l});
            }
            return sim(sc::LandSell{.x0 = a.x, .ys0 = a.y - 2 * l, .x1 = b.x, .ys1 = b.y - 2 * l, .view_level = l});
        }
        case 17:
            return sim(sc::VehicleRename{.slot = slot(r), .name = sc::make_name_text(text(r))});
        case 18:
            return sim(
                sc::StationRename{.bus = r.in(0, 1), .station = r.in(-1, 4), .name = sc::make_name_text(text(r))});
        case 19:
            // Commands the editor refuses (bank, shares, pace).
            return r.one_in(2) ? sim(sc::BankOpen{}) : sim(sc::SharesBuy{.company = r.in(0, 3), .quantity = 10});
        case 20: {
            const MapCell c = cell(r);
            static constexpr const char* kTools[] = {"raise", "lower", "level", "smooth", "set", "water", "bogus"};
            return TerrainEdit{.tool = kTools[r.pick(std::size(kTools))],
                               .x = c.x,
                               .y = c.y,
                               .radius = r.in(-1, 9),
                               .strength = r.in(0, 17),
                               .height = r.in(-1, 64)};
        }
        case 21: {
            const MapCell c = cell(r);
            return SetCellStack{.x = c.x, .y = c.y, .stack = stack_hex(r)};
        }
        case 22: {
            const MapCell c = cell(r);
            return SetCropStage{.x = c.x, .y = c.y, .stage = r.in(-1, 4)};
        }
        case 23: {
            const MapCell c = cell(r);
            return SetMaterialPile{.x = c.x, .y = c.y, .level = level(r), .units = r.in(-1, 5)};
        }
        case 24: {
            const MapCell c = cell(r);
            return PlaceFactory{.x = c.x, .y = c.y, .large = r.in(0, 2)};
        }
        case 25: {
            const MapCell c = cell(r);
            if (r.one_in(2)) {
                return AddSubsidiary{.category = r.in(-1, 21), .x = c.x, .y = c.y};
            }
            return RemoveSubsidiary{.category = r.in(-1, 21), .x = c.x, .y = c.y};
        }
        case 26: {
            const MapCell c = cell(r);
            if (r.one_in(3)) {
                return RemoveTower{.x = c.x, .y = c.y};
            }
            return SetTower{.x = c.x,
                            .y = c.y,
                            .sprite = r.one_in(6) ? r.in(0, 255) : r.in(0x96, 0xA7),
                            .built = r.in(-1, 8),
                            .target = r.in(-1, 8),
                            .growing = r.in(0, 1),
                            .protect = r.in(0, 1)};
        }
        case 27:
            return SetStopName{.bus = r.in(0, 1), .record = r.in(-1, 4), .name = text(r)};
        case 28:
            return SetVehicleName{.slot = slot(r), .name = text(r)};
        case 29: {
            const MapCell c = cell(r);
            return SetJunctionChoice{
                .x = c.x, .y = c.y, .level = level(r), .slot = slot(r), .field = r.in(-1, 4), .value = r.in(-1, 4)};
        }
        case 30:
            switch (r.u8() % 6) {
                case 0:
                    return SetMapName{.name = text(r)};
                case 1:
                    return SetScenarioProfile{.slot = r.in(0, 11)};
                case 2:
                    return SetStartCamera{.window = r.in(-1, 2),
                                          .x = r.in(-1, 128),
                                          .y = r.in(-1, 128),
                                          .zoom = r.in(0, 3),
                                          .level = r.in(-1, 16)};
                case 3:
                    return SetLoan{.slot = r.in(-1, 5),
                                   .amount = r.one_in(4) ? -1 : r.in(0, 30000) * 1000,
                                   .rate = r.in(-1, 1001),
                                   .year = r.in(0, 1000),
                                   .month = r.in(0, 13),
                                   .day = r.in(0, 32)};
                case 4:
                    return SetStammkapital{.amount = r.one_in(4) ? -1 : r.in(0, 30000) * 1000};
                default:
                    return SetEconomyIndex{.value = r.in(0, 230)};
            }
        case 31:
            return RepairJunctions{};
        // --- format tier (E3): the game's tools cannot place these, but they keep the format rules ---
        case 32: {
            const MapCell c = cell(r);
            return SetPortal{.x = c.x, .y = c.y, .level = level(r), .remove = r.in(0, 1)};
        }
        case 33: {
            static constexpr std::int32_t kPieces[] = {0xFF, 0x40, 0x41, 0x48, 0x50, 0x52, 0x8C, 0x8E, 0x80, 0x08};
            const MapCell c = cell(r);
            return SetTrackPiece{.x = c.x,
                                 .y = c.y,
                                 .level = level(r),
                                 .sprite = r.one_in(5) ? r.in(0, 255) : kPieces[r.pick(std::size(kPieces))]};
        }
        // --- raw edits (Options::raw) ---
        case 34:
        case 35: {
            const MapCell c = cell(r);
            return SetHeight{.x = c.x, .y = c.y, .height = r.one_in(8) ? r.in(-1, 70) : r.in(8, 18)};
        }
        case 36: {
            const MapCell c = cell(r);
            return SetCellSprite{.x = c.x, .y = c.y, .level = level(r), .sprite = r.in(0, 255)};
        }
        case 37:
        case 38: {
            const MapCell c = cell(r);
            return SetTrackSprite{.x = c.x, .y = c.y, .level = level(r), .sprite = r.in(0, 255)};
        }
        default: {
            const MapCell c = cell(r);
            return SetBuildingState{.x = c.x, .y = c.y, .value = r.in(-1, 256)};
        }
    }
}

// DC equals the recount of the map layers (no row is used with a count of 0, no count without a user).
inline std::optional<std::string> catalogue_error(const Document& doc) {
    tr::MapLayers m = doc.map();
    const std::vector<std::uint16_t> stored = m.dc;
    const std::vector<std::uint16_t> stored_x = m.dcx;
    m.recount();
    for (std::size_t i = 0; i < stored.size(); ++i) {
        if (stored[i] != m.dc[i]) {
            return std::format("DC[{}] = {} but the recount gives {}", i, stored[i], m.dc[i]);
        }
    }
    if (stored_x != m.dcx) {
        return std::format("the {} counts of the rows from 512 on differ from the recount ({} rows)", stored_x.size(),
                           m.dcx.size());
    }
    if (!doc.unlimited_catalogue() && doc.remake_only_catalogue()) {
        return std::string("the map uses rows from 512 on with the unlimited catalogue off");
    }
    return std::nullopt;
}

// A distinct stack for each i < 2048 (sprites below 0x80: no tower rules), as in unlimited_catalogue_test.cpp.
inline std::string distinct_stack(std::int32_t i) {
    Stack s{};
    s.fill(tr::kNoSprite);
    s[4] = static_cast<std::uint8_t>(i & 0x7F);
    s[5] = static_cast<std::uint8_t>(0x10 + ((i >> 7) & 0x0F));
    return stack_to_hex(s);
}

}  // namespace detail

// Runs one case. Returns the first broken invariant with the operation that broke it, nullopt when all held.
// Commands that throw are failures too (the editor must refuse, not throw).
inline std::optional<std::string> run_case(std::span<const std::uint8_t> input, const Tables& tables,
                                           const Options& options = {}) {
    ByteReader r(input);
    auto doc = Document::create_blank(tables, 3, "FUZZ");
    if (!doc->set_unlimited_catalogue(options.unlimited).ok()) {
        return std::optional<std::string>("the blank template refused the unlimited catalogue option");
    }
    bool mode_changed = false;    // the unlimited catalogue was switched during the run
    std::int32_t next_stack = 0;  // distinct_stack counter: every painted stack is new
    // hashes[k] = state after k applied undo steps (the history cursor).
    std::vector<std::string> hashes{doc->state_hash()};
    std::string txn_base;
    std::size_t ops = 0;
    const auto fail = [&](const std::string& what) {
        return std::optional<std::string>(std::format("op {}: {}", ops, what));
    };
    std::size_t txn_cursor = 0;
    // After the outermost commit: a stroke that changed the state is exactly one new undo step (dropping the redo
    // tail); one without a change leaves the history alone.
    const auto stroke_committed = [&]() -> std::optional<std::string> {
        const std::size_t cursor = doc->history().cursor();
        if (doc->state_hash() == txn_base) {
            if (cursor != txn_cursor) {
                return fail("a stroke without a change moved the history");
            }
            return std::nullopt;
        }
        if (cursor != txn_cursor + 1) {
            return fail(std::format("a committed stroke moved the history from {} to {}", txn_cursor, cursor));
        }
        hashes.resize(txn_cursor + 1);
        hashes.push_back(doc->state_hash());
        return std::nullopt;
    };

    while (!r.done() && ops < options.max_ops) {
        ++ops;
        const std::string before = doc->state_hash();
        const std::size_t op = r.pick(16);
        try {
            if (op == 0 && !doc->in_transaction()) {  // undo
                const std::size_t cursor = doc->history().cursor();
                const bool ok = doc->undo();
                if (ok != (cursor > 0)) {
                    return fail("undo result does not match the history");
                }
                if (ok && doc->state_hash() != hashes[cursor - 1]) {
                    return fail(std::format("undo to step {} does not restore its state", cursor - 1));
                }
                continue;
            }
            if (op == 1 && !doc->in_transaction()) {  // redo
                const std::size_t cursor = doc->history().cursor();
                const bool ok = doc->redo();
                if (ok != (cursor + 1 < hashes.size())) {
                    return fail("redo result does not match the history");
                }
                if (ok && doc->state_hash() != hashes[cursor + 1]) {
                    return fail(std::format("redo to step {} does not restore its state", cursor + 1));
                }
                continue;
            }
            if (op == 2) {  // begin a stroke
                if (!doc->in_transaction()) {
                    txn_base = before;
                    txn_cursor = doc->history().cursor();
                }
                doc->begin(std::format("stroke {}", ops));
                continue;
            }
            if (op == 3 && doc->in_transaction()) {  // end it: commit or roll back the whole stroke
                if (r.one_in(3)) {
                    while (doc->in_transaction()) {
                        if (!doc->rollback()) {
                            return fail("rollback refused inside a transaction");
                        }
                    }
                    if (doc->state_hash() != txn_base) {
                        return fail("rollback does not restore the state at begin()");
                    }
                    if (doc->history().cursor() != txn_cursor) {
                        return fail("rollback changed the history");
                    }
                } else {
                    (void)doc->commit();
                    if (!doc->in_transaction()) {
                        if (auto e = stroke_committed()) {
                            return e;
                        }
                    }
                }
                continue;
            }
            if (op == 5 && r.one_in(2)) {  // unlimited catalogue (M9.16)
                const std::size_t cursor = doc->history().cursor();
                const bool was_on = doc->unlimited_catalogue();
                if (r.one_in(3)) {  // switch the option
                    const bool on = r.one_in(2);
                    const bool in_txn = doc->in_transaction();
                    const Result res = doc->set_unlimited_catalogue(on);
                    if (in_txn && on != was_on && res.refusal != Refusal::invalid_argument) {
                        return fail("switching the unlimited catalogue inside a transaction was not refused");
                    }
                    if (!res.ok()) {
                        if (doc->state_hash() != before || doc->history().cursor() != cursor ||
                            doc->unlimited_catalogue() != was_on) {
                            return fail("a refused switch of the unlimited catalogue (" + res.message +
                                        ") changed the document");
                        }
                        if (!in_txn && res.refusal != Refusal::catalogue_full) {
                            return fail("switching the unlimited catalogue off was refused for another reason: " +
                                        res.message);
                        }
                        continue;
                    }
                    if (doc->unlimited_catalogue() != on) {
                        return fail("the unlimited catalogue switch did not take");
                    }
                    mode_changed = mode_changed || on != was_on;
                    if (doc->state_hash() == before) {
                        if (doc->history().cursor() != cursor) {
                            return fail("switching the unlimited catalogue made an undo step without a change");
                        }
                    } else {
                        // Off with rows from 512 on: the catalogue is compacted as one undo step.
                        if (on || doc->history().cursor() != cursor + 1) {
                            return fail("a switch of the unlimited catalogue changed the files without one undo step");
                        }
                        hashes.resize(cursor + 1);
                        hashes.push_back(doc->state_hash());
                    }
                } else {  // a stroke of distinct stacks: fills the catalogue, beyond 511 rows when unlimited
                    // Past 511 stacks only with the unlimited catalogue (a big stroke costs hundreds of commands).
                    const std::int32_t n = options.unlimited && r.one_in(8) ? r.in(400, 640) : r.in(1, 16);
                    const bool own = !doc->in_transaction();
                    if (own) {
                        txn_base = before;
                        txn_cursor = cursor;
                    }
                    doc->begin(std::format("fill {}", ops));
                    for (std::int32_t i = 0; i < n; ++i) {
                        const std::string at = doc->state_hash();
                        const std::int32_t k = next_stack++ % 2048;
                        const Command c =
                            SetCellStack{.x = k % 128, .y = 2 + (k / 128) % 120, .stack = detail::distinct_stack(k)};
                        const Result res = doc->execute(c);
                        if (!res.ok() && doc->state_hash() != at) {
                            return fail("refused " + to_string(c) + " (" + res.message + ") changed the document");
                        }
                        if (!res.ok() && res.refusal == Refusal::catalogue_full && doc->unlimited_catalogue() &&
                            doc->map().cell_types() < sim::transport::kMaxCellTypes) {
                            return fail("the unlimited catalogue refused a stack below its cap: " + res.message);
                        }
                    }
                    (void)doc->commit();
                    if (own) {
                        if (auto e = stroke_committed()) {
                            return e;
                        }
                    }
                }
                if (auto e = detail::catalogue_error(*doc)) {
                    return fail("after an unlimited-catalogue step: " + *e);
                }
                continue;
            }
            const Command c = detail::command(r, *doc, options.raw);
            if (op == 4) {  // dry run
                if (std::holds_alternative<SimCommand>(c) || needs_format_tier(c)) {
                    (void)doc->try_command(c);
                    if (doc->state_hash() != before) {
                        return fail("a dry run of " + to_string(c) + " changed the document");
                    }
                }
                continue;
            }
            const std::size_t cursor = doc->history().cursor();
            const bool in_txn = doc->in_transaction();
            const Result res = doc->execute(c);
            if (!res.ok() && doc->state_hash() != before) {
                return fail("refused " + to_string(c) + " (" + res.message + ") changed the document");
            }
            if (!in_txn) {
                if (doc->state_hash() == before) {
                    if (doc->history().cursor() != cursor) {
                        return fail(to_string(c) + " made an undo step without a change");
                    }
                } else {
                    if (doc->history().cursor() != cursor + 1) {
                        return fail(to_string(c) + " changed the document without one undo step");
                    }
                    hashes.resize(cursor + 1);
                    hashes.push_back(doc->state_hash());
                }
            }
            if (auto e = detail::catalogue_error(*doc)) {
                return fail("after " + to_string(c) + ": " + *e);
            }
        } catch (const std::exception& e) {
            return fail(std::string("exception: ") + e.what());
        }
        if (options.validate_every != 0 && ops % options.validate_every == 0) {
            (void)validate(*doc, {.track_kinds = true});
        }
    }
    try {
        if (doc->in_transaction()) {
            while (doc->in_transaction()) {
                (void)doc->commit();
            }
            if (auto e = stroke_committed()) {
                return e;
            }
        }
        if (auto e = detail::catalogue_error(*doc)) {
            return fail("at the end: " + *e);
        }
        if (Document::files_hash(doc->to_save_set()) != doc->state_hash()) {
            return fail("the state hash is not the hash of the files the document writes");
        }
        const std::vector<Finding> findings = validate(*doc, {.track_kinds = true});
        if (!options.raw) {
            for (const Finding& f : findings) {
                const RuleInfo* rule = find_rule(f.rule);
                if (f.severity == Severity::error && rule != nullptr && rule->tier == RuleTier::format) {
                    return fail(std::format("tool commands only, but the validator reports {} at ({}, {}): {}", f.rule,
                                            f.x, f.y, f.message));
                }
            }
        }
        // The journal replays to the same state. The unlimited-catalogue switch is a document setting, not a
        // journaled command: after the mode changed the journal alone cannot reproduce the run.
        const std::string final_hash = doc->state_hash();
        if (!mode_changed) {
            auto fresh = Document::create_blank(tables, 3, "FUZZ");
            if (!fresh->set_unlimited_catalogue(options.unlimited).ok()) {
                return fail("the fresh document refused the unlimited catalogue option");
            }
            std::string error;
            if (!replay(*fresh, doc->journal().entries(), &error)) {
                return fail("journal replay failed: " + error);
            }
            if (fresh->state_hash() != final_hash) {
                return fail("journal replay gives another state");
            }
        }
        // Undo everything, then redo the applied steps (a redo tail may follow them).
        const std::size_t applied = doc->history().cursor();
        while (doc->undo()) {
        }
        if (doc->state_hash() != hashes.front()) {
            return fail("undo of every step does not give the template");
        }
        for (std::size_t k = 0; k < applied; ++k) {
            if (!doc->redo()) {
                return fail(std::format("redo {} of {} refused", k + 1, applied));
            }
        }
        if (doc->state_hash() != final_hash) {
            return fail("redo of every applied step does not give the final state");
        }
        // What the document writes opens again to the same files.
        save::SaveSet set = doc->written_set();
        const std::string written = Document::files_hash(set);
        auto again = Document::open_set(std::move(set), tables, "fuzz", doc->map_info());
        if (again->state_hash() != written) {
            return fail("the written set opens to another state");
        }
    } catch (const std::exception& e) {
        return fail(std::string("exception at the end: ") + e.what());
    }
    return std::nullopt;
}

}  // namespace oa4::editor::fuzz
