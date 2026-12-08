#include "oa4/sim/commands/execute.hpp"

#include <algorithm>
#include <array>
#include <optional>
#include <span>
#include <string>
#include <type_traits>

#include "oa4/core/log.hpp"
#include "oa4/sim/arith.hpp"
#include "oa4/sim/bank.hpp"
#include "oa4/sim/city/buildings.hpp"
#include "oa4/sim/city/goods.hpp"
#include "oa4/sim/city/growth.hpp"
#include "oa4/sim/city/market.hpp"
#include "oa4/sim/city/news.hpp"
#include "oa4/sim/city/state.hpp"
#include "oa4/sim/city/trading.hpp"
#include "oa4/sim/economy.hpp"
#include "oa4/sim/transport/commerce.hpp"
#include "oa4/sim/transport/construction.hpp"
#include "oa4/sim/transport/movement.hpp"
#include "oa4/sim/transport/network.hpp"
#include "oa4/sim/transport/portal.hpp"
#include "oa4/sim/transport/schedule.hpp"
#include "oa4/sim/transport/super_project.hpp"

namespace oa4::sim::cmd {
namespace {

namespace tr = transport;

constexpr std::int32_t kBanker = 0x1C;  // banker portrait (economy.md 9.1, 9.3)
constexpr std::int32_t kMsgClosed = 0x404;
constexpr std::int32_t kMsgCash = 0x0C;

Result refuse(Reason r, std::int32_t a = 0, std::int32_t b = 0) {
    Result out;
    out.reason = r;
    out.message_a = a;
    out.message_b = b;
    return out;
}

bool flag(std::int32_t v) noexcept {
    return v == 0 || v == 1;
}

// Money fields a booking or trade touches; the editor's free commands restore them afterwards.
struct Money {
    std::int64_t cash = 0;
    std::array<History, 3> income{};
    std::array<History, 3> expense{};
    std::int32_t sales_gain = 0;
    std::int32_t interest_income = 0;
    std::int32_t expense_misc = 0;
    std::int32_t expense_fees = 0;
    std::int32_t expense_loan_interest = 0;

    static Money of(const GameState& s) {
        return {.cash = s.cash,
                .income = s.income,
                .expense = s.expense,
                .sales_gain = s.sales_gain,
                .interest_income = s.interest_income,
                .expense_misc = s.expense_misc,
                .expense_fees = s.expense_fees,
                .expense_loan_interest = s.expense_loan_interest};
    }
    void restore(GameState& s) const {
        s.cash = cash;
        s.income = income;
        s.expense = expense;
        s.sales_gain = sales_gain;
        s.interest_income = interest_income;
        s.expense_misc = expense_misc;
        s.expense_fees = expense_fees;
        s.expense_loan_interest = expense_loan_interest;
    }
};

// Runs `body` as a free (editor) action when `free`: every affordability test passes (cash at the cap) and all
// money fields are restored afterwards, so nothing is booked.
template <class F>
auto with_money(GameState& s, bool free, F&& body) {
    if (!free) {
        return body();
    }
    const Money before = Money::of(s);
    s.cash = kCashMax;
    auto r = body();
    before.restore(s);
    return r;
}

Result from_transport(const tr::ActionResult& r, bool bus_tool) {
    using tr::Refusal;
    Result out;
    out.index = r.slot;
    out.amount = r.amount;
    switch (r.refusal) {
        case Refusal::none:
            return out;
        case Refusal::invalid_argument:
            out = refuse(Reason::invalid_argument);
            break;
        case Refusal::cannot_afford:
            out = refuse(Reason::cannot_afford, 0, kMsgCash);
            break;
        case Refusal::slot_occupied:
            out = refuse(Reason::slot_occupied, 0x19, 0x3C);
            break;
        case Refusal::slot_empty:
            out = refuse(Reason::slot_empty, 0, 0x3D);
            break;
        case Refusal::on_map:
            out = refuse(Reason::on_map, 0x16, 0x3E);
            break;
        case Refusal::slope_or_switch:
            out = refuse(Reason::slope_or_switch, 0, bus_tool ? 0x38 : 0x37);
            break;
        case Refusal::wrong_piece:
            out = refuse(Reason::wrong_piece, 0, 0x39);
            break;
        case Refusal::no_track:
            out = refuse(Reason::no_track, 0, 0x3F);
            break;
        case Refusal::cell_occupied:
            out = refuse(Reason::cell_occupied, 0, 0x3C);
            break;
        case Refusal::layout_failed:
            out = refuse(Reason::layout_failed, 0x16, 0x39);
            break;
        case Refusal::no_vehicle:
            out = refuse(Reason::no_vehicle, 0x23, bus_tool ? 0x47 : 0x46);
            break;
        case Refusal::bus_in_train_tool:
            out = refuse(Reason::bus_in_train_tool, 0, 0x43);
            break;
        case Refusal::train_in_bus_tool:
            out = refuse(Reason::train_in_bus_tool, 0, 0x42);
            break;
        case Refusal::project_train:
            out = refuse(Reason::project_train, 0, 0x54);
            break;
        case Refusal::stage_refused:
            out = refuse(Reason::stage_refused);
            break;
        case Refusal::catalogue_full:
            out = refuse(Reason::catalogue_full, 0x23, 0xD1);
            break;
        case Refusal::rebuild_failed:
            out = refuse(Reason::rebuild_failed);
            break;
    }
    out.index = r.slot;
    return out;
}

// The bank's opening check (9.1); fixes the visit's rate when open.
std::optional<Result> bank_refusal(const Target& t) {
    const bank::Opening o = bank::open(*t.state, *t.rules);
    switch (o.refusal) {
        case bank::Refusal::none:
            return std::nullopt;
        case bank::Refusal::event_closed:
            return refuse(Reason::bank_closed, 0, kMsgClosed);
        default:
            return refuse(Reason::bank_closed, kBanker, o.text);
    }
}

// Banker portrait 0x1C + size class by the digit count of loans + amount (economy.md 9.3 step 1).
std::int32_t banker(const GameState& s, std::int32_t amount) {
    std::int64_t total = static_cast<std::int64_t>(s.loans) + amount;
    total = total < 0 ? -total : total;
    const std::size_t digits = std::to_string(total).size();
    return kBanker + (digits < 5 ? 0 : (digits <= 7 ? 1 : 2));
}

Result run(const BankOpen& /*c*/, const Target& t, bool /*free*/) {
    if (auto r = bank_refusal(t)) {
        return *r;
    }
    Result out;
    out.code = t.state->bank_rate;
    return out;
}

Result run(const LoanTake& c, const Target& t, bool free) {
    if (c.term < 1 || c.term > t.rules->params.bank_max_term || c.amount < 0 || c.amount > 999'999'999) {
        return refuse(Reason::invalid_argument);
    }
    if (auto r = bank_refusal(t)) {
        return *r;
    }
    GameState& s = *t.state;
    const std::int32_t speaker = banker(s, c.amount);
    const Money before = Money::of(s);
    const bank::LoanOutcome o = bank::take_loan(s, c.amount, static_cast<unsigned>(c.term), *t.rules);
    switch (o.result) {
        case bank::LoanResult::amount_zero:
            return refuse(Reason::amount_zero, speaker, 0x59);
        case bank::LoanResult::over_limit:
            return refuse(Reason::over_limit, speaker, 0x58);
        case bank::LoanResult::rich:
            return refuse(Reason::rich, speaker, 0x5A);
        case bank::LoanResult::no_slot:
            // The English floppy has no own text for it: its banker says dialogue line 0x5A (#274).
            if (currency_rules(t.rules->params.currency).loan_slot_dialog) {
                return refuse(Reason::no_loan_slot, speaker, 0x5A);
            }
            return refuse(Reason::no_loan_slot, 0, kMsgClosed);
        case bank::LoanResult::ok:
            break;
    }
    Result out;
    out.index = o.slot;
    out.amount = free ? 0 : o.interest;
    if (free) {
        before.restore(s);  // the editor sets a loan without paying interest or receiving the money
    }
    bank::compact_loans(s);
    if (o.big_loan_news && !free) {
        out.news = true;
        if (t.city != nullptr) {
            (void)city::news_event(*t.city, s, 0x32);
        }
    }
    return out;
}

Result run(const LoanRepay& c, const Target& t, bool free) {
    if (c.slot < 0 || c.slot >= static_cast<std::int32_t>(kLoanSlots)) {
        return refuse(Reason::invalid_argument);
    }
    if (!free) {
        return refuse(Reason::no_early_repayment);  // economy.md 9.4: loans cannot be repaid early
    }
    GameState& s = *t.state;
    Loan& loan = s.loan_slots[static_cast<std::size_t>(c.slot)];
    if (loan.empty()) {
        return refuse(Reason::invalid_argument);
    }
    loan = Loan{};
    bank::compact_loans(s);
    Result out;
    out.index = c.slot;
    return out;
}

bool train_slot(std::int32_t slot) noexcept {
    return slot >= 0 && slot < static_cast<std::int32_t>(tr::kFirstBusSlot);
}
bool bus_slot(std::int32_t slot) noexcept {
    return slot >= static_cast<std::int32_t>(tr::kFirstBusSlot) &&
           slot < static_cast<std::int32_t>(tr::kFirstProjectSlot);
}

Result run(const VehicleBuy& c, const Target& t, bool free) {
    if (!train_slot(c.slot) && !bus_slot(c.slot)) {
        return refuse(Reason::invalid_argument);
    }
    const bool bus = bus_slot(c.slot);
    const auto slot = static_cast<unsigned>(c.slot);
    if (c.model < 0 || c.cars < 0) {
        return refuse(Reason::invalid_argument);
    }
    if (!bus && !free) {
        t.state->vehicle_value_discount = false;  // the train window buys in buy mode (DS:0x1084 = 0)
    }
    const tr::ActionResult r = with_money(*t.state, free, [&] {
        return bus ? tr::buy_bus(*t.net, *t.state, slot, static_cast<unsigned>(c.model))
                   : tr::buy_train(*t.net, *t.state, slot, static_cast<unsigned>(c.model),
                                   static_cast<unsigned>(c.cars));
    });
    Result out = from_transport(r, bus);
    if (free) {
        out.amount = 0;
    }
    return out;
}

Result run(const VehicleSell& c, const Target& t, bool free) {
    if (!train_slot(c.slot) && !bus_slot(c.slot)) {
        return refuse(Reason::invalid_argument);
    }
    const bool bus = bus_slot(c.slot);
    const auto slot = static_cast<unsigned>(c.slot);
    if (!bus && !free) {
        // The sell button of the train window sets DS:0x1084 = 1 and nothing resets it, refused sale or not.
        t.state->vehicle_value_discount = true;
    }
    const tr::ActionResult r = with_money(*t.state, free, [&] {
        return bus ? tr::sell_bus(*t.net, *t.state, slot) : tr::sell_train(*t.net, *t.state, slot);
    });
    Result out = from_transport(r, bus);
    if (free) {
        out.amount = 0;
    }
    return out;
}

Result run(const VehiclePlace& c, const Target& t, bool free) {
    if (!train_slot(c.slot) && !bus_slot(c.slot)) {
        return refuse(Reason::invalid_argument);
    }
    const bool bus = bus_slot(c.slot);
    const tr::ActionResult r = with_money(*t.state, free, [&] {
        return tr::place_vehicle(*t.net, *t.state, static_cast<unsigned>(c.slot), c.x, c.y, c.level, bus);
    });
    Result out = from_transport(r, bus);
    if (free) {
        out.amount = 0;
    }
    return out;
}

Result run(const VehicleRemove& c, const Target& t, bool free) {
    if (!flag(c.bus_tool) || c.selected < 0 || c.selected >= static_cast<std::int32_t>(tr::kFirstProjectSlot) ||
        !tr::MapLayers::inside(c.x, c.y) || c.level < 0 || c.level >= tr::kDrLevels) {
        return refuse(Reason::invalid_argument);
    }
    const tr::ActionResult r = with_money(*t.state, free, [&] {
        return tr::remove_vehicle(*t.net, *t.state, c.x, c.y, c.level, c.bus_tool != 0,
                                  static_cast<unsigned>(c.selected));
    });
    Result out = from_transport(r, c.bus_tool != 0);
    if (free) {
        out.amount = 0;
    }
    return out;
}

Result run(const VehicleReverse& c, const Target& t, bool /*free*/) {
    if (!train_slot(c.slot) && !bus_slot(c.slot)) {
        return refuse(Reason::invalid_argument);
    }
    const auto slot = static_cast<unsigned>(c.slot);
    const tr::Vehicle& v = t.net->vehicles[slot];
    if (v.model == 0 || !v.on_map()) {
        return refuse(Reason::invalid_argument);
    }
    tr::reverse(*t.net, slot);
    Result out;
    out.index = c.slot;
    return out;
}

void set_bit(tr::StopTable& table, std::size_t rec, std::size_t base, unsigned index, bool on) {
    const std::size_t off = base + index / 8;
    const auto bit = static_cast<std::uint8_t>(1U << (index % 8));
    const std::uint8_t b = table.byte(rec, off);
    table.set_byte(rec, off, static_cast<std::uint8_t>(on ? (b | bit) : (b & ~bit)));
}

Result run(const ScheduleSet& c, const Target& t, bool /*free*/) {
    const bool bus = bus_slot(c.slot);
    const bool valid_departure = (c.departure >= 0 && c.departure <= 11) || c.departure == 14 || c.departure == 15;
    if ((!train_slot(c.slot) && !bus) || !valid_departure || !flag(c.pm) || !flag(c.turn)) {
        return refuse(Reason::invalid_argument);
    }
    tr::Network& net = *t.net;
    tr::StopTable& table = bus ? net.bus_stops : net.stations;
    if (c.stop < 0 || static_cast<std::size_t>(c.stop) >= table.count() ||
        !table.active(static_cast<std::size_t>(c.stop))) {
        return refuse(Reason::invalid_argument);
    }
    if (net.vehicles[static_cast<std::size_t>(c.slot)].model == 0) {
        return refuse(Reason::slot_empty);
    }
    const auto rec = static_cast<std::size_t>(c.stop);
    const auto index = static_cast<unsigned>(bus ? c.slot - static_cast<std::int32_t>(tr::kFirstBusSlot) : c.slot);
    const std::size_t off = tr::kStopNibbles + index / 2;
    const std::uint8_t b = table.byte(rec, off);
    const auto nib = static_cast<unsigned>(c.departure);
    table.set_byte(rec, off,
                   static_cast<std::uint8_t>((index % 2 == 0) ? ((b & 0xF0U) | nib) : ((b & 0x0FU) | (nib << 4U))));
    set_bit(table, rec, tr::kStopPm, index, c.pm != 0);
    set_bit(table, rec, tr::kStopTurn, index, c.turn != 0);
    Result out;
    out.index = c.slot;
    return out;
}

// Schedule window edits (transport.md 4.10): rebuilt list, the window's handler, router, redraw.
Result run(const ScheduleStop& c, const Target& t, bool /*free*/) {
    if ((!train_slot(c.slot) && !bus_slot(c.slot)) || c.edit < 0 || c.edit > 6 || c.row < 0 ||
        c.row >= static_cast<std::int32_t>(tr::kStopRows)) {
        return refuse(Reason::invalid_argument);
    }
    tr::Network& net = *t.net;
    const tr::Vehicle& v = net.vehicles[static_cast<std::size_t>(c.slot)];
    if (v.model == 0) {
        return refuse(Reason::slot_empty);
    }
    tr::StopEditRequest req;
    req.slot = static_cast<unsigned>(c.slot);
    req.edit = static_cast<tr::StopEdit>(c.edit);
    req.row = c.row;
    req.value = c.value;
    req.extend = static_cast<std::uint32_t>(c.extend);
    req.hour = t.state->hour;
    req.sub_tick = t.state->sub_tick;
    const tr::StopEditResult r = tr::stop_edit(net, req);
    if (r.refused) {
        Result out = refuse(Reason::schedule_refused, r.message_a, r.message_b);
        out.index = c.slot;
        return out;
    }
    if (!r.done) {
        return refuse(Reason::no_effect);
    }
    Result out;
    out.index = c.slot;
    return out;
}

// text_input (5560:000c) on a name field: the text padded with zeros to 17 bytes, then a zero byte.
template <std::size_t N>
bool write_name(std::span<std::uint8_t, N> field, const NameText& n) {
    const std::string text = name_text(n);
    if (n.length < 1 || n.length > NameText::kMaxLength) {
        return false;
    }
    for (const char ch : text) {
        if (static_cast<unsigned char>(ch) < 0x20 || static_cast<unsigned char>(ch) > 0x7A) {
            return false;
        }
    }
    for (std::size_t i = 0; i <= static_cast<std::size_t>(NameText::kMaxLength) && i < N; ++i) {
        field[i] = i < text.size() ? static_cast<std::uint8_t>(text[i]) : 0;
    }
    return true;
}

Result run(const VehicleRename& c, const Target& t, bool /*free*/) {
    if (!train_slot(c.slot) && !bus_slot(c.slot)) {
        return refuse(Reason::invalid_argument);
    }
    tr::Vehicle& v = t.net->vehicles[static_cast<std::size_t>(c.slot)];
    if (v.model == 0) {
        return refuse(Reason::slot_empty);
    }
    if (!write_name(std::span<std::uint8_t, 18>(v.name), c.name)) {
        return refuse(Reason::invalid_argument);
    }
    Result out;
    out.index = c.slot;
    return out;
}

Result run(const StationRename& c, const Target& t, bool /*free*/) {
    if (!flag(c.bus)) {
        return refuse(Reason::invalid_argument);
    }
    tr::StopTable& table = c.bus != 0 ? t.net->bus_stops : t.net->stations;
    if (c.station < 0 || static_cast<std::size_t>(c.station) >= table.count() ||
        !table.active(static_cast<std::size_t>(c.station))) {
        return refuse(Reason::invalid_argument);
    }
    constexpr std::size_t kNameOffset = 0x10;
    const auto rec = static_cast<std::size_t>(c.station);
    std::array<std::uint8_t, 18> field{};
    for (std::size_t i = 0; i < field.size(); ++i) {
        field[i] = table.byte(rec, kNameOffset + i);
    }
    if (!write_name(std::span<std::uint8_t, 18>(field), c.name)) {
        return refuse(Reason::invalid_argument);
    }
    for (std::size_t i = 0; i < field.size(); ++i) {
        table.set_byte(rec, kNameOffset + i, field[i]);  // 0x10..0x20 and 0x21 (last-boarding hour) = 0
    }
    Result out;
    out.index = c.station;
    return out;
}

Result run(const ScheduleMonths& c, const Target& t, bool /*free*/) {
    if ((!train_slot(c.slot) && !bus_slot(c.slot)) || c.mask < 0 || c.mask > 0xFFF) {
        return refuse(Reason::invalid_argument);
    }
    tr::Vehicle& v = t.net->vehicles[static_cast<std::size_t>(c.slot)];
    if (v.model == 0) {
        return refuse(Reason::slot_empty);
    }
    v.month_mask = static_cast<std::uint16_t>(c.mask);
    Result out;
    out.index = c.slot;
    return out;
}

Result run(const TrackDrag& c, const Target& t, bool free) {
    const bool axis_only = c.tool == static_cast<std::int32_t>(tr::TrackTool::road) ||
                           c.tool == static_cast<std::int32_t>(tr::TrackTool::bridge_road) ||
                           c.tool == static_cast<std::int32_t>(tr::TrackTool::tunnel_rail) ||
                           c.tool == static_cast<std::int32_t>(tr::TrackTool::tunnel_road);
    if (c.tool < 0 || c.tool > static_cast<std::int32_t>(tr::TrackTool::monorail) || !flag(c.remove) ||
        !flag(c.connect) || c.dir < -1 || c.dir > 7 || (axis_only && c.dir >= 0 && c.dir % 2 == 0) || c.steps < 0 ||
        c.steps > 127 || c.view_level < 0 || c.view_level > 15 || c.tunnel_level < 0 || c.tunnel_level > 11 ||
        c.x < 0 || c.x > 127 || c.ys < -2 * 15 || c.ys > 127) {
        return refuse(Reason::invalid_argument);
    }
    const tr::DragRequest req{.tool = static_cast<tr::TrackTool>(c.tool),
                              .remove = c.remove != 0,
                              .x = c.x,
                              .ys = c.ys,
                              .view_level = c.view_level,
                              .tunnel_level = c.tunnel_level,
                              .dir = c.dir,
                              .steps = c.steps,
                              .connect = c.connect != 0};
    const tr::DragResult r = tr::track_drag(*t.net, *t.state, req, free, true);
    if (!r.refusal.none()) {
        Result out = refuse(Reason::start_refused, r.refusal.a, r.refusal.b);
        out.price = r.price.shown();  // the tunnel tool's failed extent still has a price in the preview (#322)
        return out;
    }
    if (r.refused_cash) {
        Result out = refuse(Reason::cannot_afford, 0, kMsgCash);
        out.index = r.level;  // the drag's level: the tool draws its line there (ui.md 16.3)
        out.price = r.price.shown();
        return out;
    }
    Result out;
    out.amount = r.booked;
    out.code = r.built;
    out.index = r.level;
    out.price = r.price.shown();
    if (!r.messages.empty()) {
        out.message_a = r.messages.front().a;
        out.message_b = r.messages.front().b;
    }
    return out;
}

Result run(const TrackSlope& c, const Target& t, bool free) {
    if (!flag(c.road) || !flag(c.remove) || !flag(c.connect) || c.variant < 1 || c.variant > 4 || c.view_level < 0 ||
        c.view_level > 15 || c.x < 0 || c.x > 127 || c.ys < -2 * 15 || c.ys > 127) {
        return refuse(Reason::invalid_argument);
    }
    const tr::SlopeRequest req{.road = c.road != 0,
                               .variant = c.variant,
                               .remove = c.remove != 0,
                               .x = c.x,
                               .ys = c.ys,
                               .view_level = c.view_level,
                               .connect = c.connect != 0};
    const tr::SlopeResult r = tr::slope_tool(*t.net, *t.state, req, free, true);
    if (!r.refusal.none()) {
        return refuse(r.refusal == tr::Message{.a = 0x23, .b = 0xD1} ? Reason::catalogue_full : Reason::start_refused,
                      r.refusal.a, r.refusal.b);
    }
    if (r.refused_cash) {
        return refuse(Reason::cannot_afford, 0, kMsgCash);
    }
    Result out;
    out.amount = r.booked;
    out.code = r.written;
    if (c.connect != 0) {
        out.index = r.connected;
    }
    return out;
}

Result run(const StationTool& c, const Target& t, bool free) {
    if (!flag(c.bus) || !flag(c.remove) || !flag(c.rails) || c.type < 0 || c.type > 7 || c.view_level < 0 ||
        c.view_level > 15 || c.x < 0 || c.x > 127 || c.ys < -2 * 15 || c.ys > 127) {
        return refuse(Reason::invalid_argument);
    }
    tr::StationRequest req{.bus = c.bus != 0,
                           .type = c.type,
                           .remove = c.remove != 0,
                           .x = c.x,
                           .ys = c.ys,
                           .view_level = c.view_level,
                           .prices = {},
                           .rails = c.rails != 0};
    // The live price words, once the city copied them from its tables (all 0 = not initialised: the table values).
    if (t.city != nullptr &&
        std::ranges::any_of(t.city->state.building_prices, [](std::int16_t w) { return w != 0; })) {
        req.prices = t.city->state.building_prices;
    }
    const tr::StationResult r = tr::station_tool(*t.net, *t.state, req, free, true);
    if (r.code != 0) {
        Result out = refuse(Reason::position_refused);
        out.code = r.code;
        return out;
    }
    if (r.refused_cash) {
        return refuse(Reason::cannot_afford, 0, kMsgCash);
    }
    Result out;
    out.amount = r.booked;
    out.index = r.record;
    out.code = r.stage;
    if (r.message == tr::Message{.a = 0x23, .b = 0xD1}) {
        out.reason = Reason::catalogue_full;
    } else if (!r.message.none()) {
        out.reason = Reason::record_failed;  // booked anyway (quirk 23)
    }
    out.message_a = r.message.a;
    out.message_b = r.message.b;
    return out;
}

Result run(const StationStage& c, const Target& t, bool free) {
    if (c.station < 0 || static_cast<std::size_t>(c.station) >= tr::kStationCount || !flag(c.expand) ||
        c.view_level < 0 || c.view_level > 15) {
        return refuse(Reason::invalid_argument);
    }
    const tr::ActionResult r = tr::apply_station_stage(*t.net, *t.state, static_cast<std::size_t>(c.station),
                                                       c.expand != 0, c.view_level, free);
    Result out = from_transport(r, false);
    out.index = c.station;
    return out;
}

Result from_building(const city::BuildingResult& r, city::City& c, GameState& state, bool free) {
    Result out;
    out.code = r.code;
    out.amount = r.booked;
    out.index = r.subsidiary;
    out.message_a = r.message.a;
    out.message_b = r.message.b;
    if (r.refused_cash) {
        out.reason = Reason::cannot_afford;
        out.message_b = kMsgCash;
    } else if (r.message == tr::Message{.a = 0x23, .b = 0xD1}) {
        out.reason = Reason::catalogue_full;
    } else if (r.message == tr::Message{.a = 0x14, .b = 0x25}) {
        out.reason = Reason::no_materials;
    } else if (r.code != 0) {
        out.reason = Reason::building_refused;  // after the booking the money stays spent (quirk, 3.8.5d)
    }
    // A click that passed the validation but stopped at the cash, catalogue or materials step books nothing; its
    // amount is the price the tools show (2282:17a6 prices every validated cell, transport.md 3.8.5c).
    if (!out.ok() && r.code == 0 && r.booked == 0) {
        out.amount = r.build + r.land;
    }
    // The news of the click (the editor's free commands raise none).
    if (!free) {
        for (const int n : r.news) {
            out.news = city::news_event(c, state, static_cast<unsigned>(n)) != 0 || out.news;
        }
    }
    return out;
}

// A copy of everything a command can change (validate(), and the trial run of building_replace). The City copy points
// at the Network copy and at a copy of the generator (no trace).
class TargetCopy {
public:
    explicit TargetCopy(const Target& t) : state_(*t.state), rules_(*t.rules) {
        if (t.net != nullptr) {
            net_.emplace(*t.net);
        }
        if (t.city != nullptr) {
            city_.emplace(*t.city);
            city_->net = net_ ? &*net_ : t.city->net;
            if (t.city->rng != nullptr) {
                rng_ = *t.city->rng;
                rng_.set_trace(nullptr);
                city_->rng = &rng_;
            }
        }
        if (t.controls != nullptr) {
            controls_ = *t.controls;
        }
        // set_rule changes the copied options; the others read them as before.
        target_ = Target{.state = &state_,
                         .rules = &rules_,
                         .net = net_ ? &*net_ : nullptr,
                         .city = city_ ? &*city_ : nullptr,
                         .controls = t.controls != nullptr ? &controls_ : nullptr,
                         .edit_rules = t.edit_rules != nullptr ? &rules_ : nullptr};
    }
    TargetCopy(const TargetCopy&) = delete;
    TargetCopy& operator=(const TargetCopy&) = delete;
    TargetCopy(TargetCopy&&) = delete;
    TargetCopy& operator=(TargetCopy&&) = delete;
    ~TargetCopy() = default;
    [[nodiscard]] const Target& target() const noexcept { return target_; }

private:
    GameState state_;
    RuleOptions rules_;
    std::optional<tr::Network> net_;
    std::optional<city::City> city_;
    Rng rng_;
    Controls controls_{};
    Target target_{};
};

bool building_args(std::int32_t tool, std::int32_t group, std::int32_t x, std::int32_t ys, std::int32_t view) {
    return ((tool >= 10 && tool <= 18) || tool == city::kAirportTool || tool == city::kPortTool) && group >= 0 &&
           group <= 2 && x >= 0 && x <= 127 && ys >= -2 * 15 && ys <= 127 && view >= 0 && view <= 15;
}

// The building-tool handler 2282:000a increments the RNG mix counter 6a1a:762C on entry, before any check, so refused
// clicks count too (rng.md, transport.md 9). The remake counts one step per click command.
void note_tool_click(const Target& t) {
    if (t.city != nullptr && t.city->rng != nullptr) {
        t.city->rng->note_action();
    }
}

Result run_building(const city::BuildingRequest& req, const Target& t, bool free) {
    note_tool_click(t);
    if (city::building_kind(*t.city, req.tool, req.variant, req.group).cls == city::BuildingClass::none) {
        return refuse(Reason::invalid_argument);
    }
    const city::BuildingResult r = city::building_tool(*t.city, *t.state, req, free, true);
    return from_building(r, *t.city, *t.state, free);
}

Result run(const BuildingPlace& c, const Target& t, bool free) {
    if (!building_args(c.tool, c.group, c.x, c.ys, c.view_level) || c.storeys < 0 || c.storeys > 16) {
        return refuse(Reason::invalid_argument);
    }
    return run_building({.tool = c.tool,
                         .variant = c.variant,
                         .group = c.group,
                         .storeys = c.storeys,
                         .remove = false,
                         .x = c.x,
                         .ys = c.ys,
                         .view_level = c.view_level},
                        t, free);
}

Result run(const BuildingRemove& c, const Target& t, bool free) {
    if (!building_args(c.tool, c.group, c.x, c.ys, c.view_level)) {
        return refuse(Reason::invalid_argument);
    }
    if (!free && city::unreserve_at(*t.city, c.x, c.ys)) {
        return {};  // a reservation under the cursor goes first (3.8.5i): free, nothing built, nothing to pay
    }
    return run_building({.tool = c.tool,
                         .variant = c.variant,
                         .group = c.group,
                         .remove = true,
                         .x = c.x,
                         .ys = c.ys,
                         .view_level = c.view_level},
                        t, free);
}

Result replace_once(const city::BuildingRequest& req, const Target& t) {
    const city::ReplaceResult r = city::building_replace(*t.city, *t.state, req);
    Result out = from_building(r.build, *t.city, *t.state, false);
    if (r.build.refused_cash || out.ok()) {
        out.amount = r.build.refused_cash ? r.total : r.booked;  // the full price (the tools show it as the price)
    }
    if (r.build.code == city::kReplaceOwn || r.build.code == city::kReplaceTrack) {
        out.reason = Reason::building_refused;
    }
    return out;
}

Result run(const BuildingReplace& c, const Target& t, bool free) {
    // The map editor places with its own tools; the extra belongs to the game.
    if (free || !building_args(c.tool, c.group, c.x, c.ys, c.view_level) || c.storeys < 0 || c.storeys > 16) {
        return refuse(Reason::invalid_argument);
    }
    if (city::building_kind(*t.city, c.tool, c.variant, c.group).cls == city::BuildingClass::none) {
        return refuse(Reason::invalid_argument);
    }
    const city::BuildingRequest req{.tool = c.tool,
                                    .variant = c.variant,
                                    .group = c.group,
                                    .storeys = c.storeys,
                                    .remove = false,
                                    .x = c.x,
                                    .ys = c.ys,
                                    .view_level = c.view_level};
    note_tool_click(t);
    // All or nothing: a refusal after the cells were cleared (validation, cash, materials, a full table) must leave
    // the game as it was, so the click runs on a copy first.
    {
        const TargetCopy trial(t);
        if (Result r = replace_once(req, trial.target()); !r.ok()) {
            return r;
        }
    }
    return replace_once(req, t);
}

Result run(const Demolish& c, const Target& t, bool free) {
    if (c.x < 0 || c.x > 127 || c.y < 0 || c.y > 127 || c.level < 0 || c.level > 15) {
        return refuse(Reason::invalid_argument);
    }
    city::BuildingRequest req;
    if (!city::building_at(*t.city, c.x, c.y, c.level, req)) {
        note_tool_click(t);  // the original's remove click on empty ground still enters the handler
        Result out = refuse(Reason::building_refused, 0x14, 0x28);
        out.code = -7;
        return out;
    }
    req.remove = true;
    req.x = c.x;
    req.ys = c.y - 2 * c.level;
    req.view_level = c.level;  // the top-level search then starts at the building's level
    return run_building(req, t, free);
}

Result run(const BuildingReserve& c, const Target& t, bool free) {
    // The map editor places with its own tools; the extra belongs to the game.
    if (free || !building_args(c.tool, c.group, c.x, c.ys, c.view_level) || c.storeys < 0 || c.storeys > 16) {
        return refuse(Reason::invalid_argument);
    }
    const city::BuildingRequest req{.tool = c.tool,
                                    .variant = c.variant,
                                    .group = c.group,
                                    .storeys = c.storeys,
                                    .remove = false,
                                    .x = c.x,
                                    .ys = c.ys,
                                    .view_level = c.view_level};
    if (city::building_kind(*t.city, c.tool, c.variant, c.group).cls == city::BuildingClass::none) {
        return refuse(Reason::invalid_argument);
    }
    const city::BuildingResult r = city::reserve_building(*t.city, *t.state, req, true);
    return from_building(r, *t.city, *t.state, true);
}

// Remake, Modern only (#365): the demolish tool on a material pile: move it to the nearest free cell, or delete it.
Result run(const DemolishGoods& c, const Target& t, bool free) {
    if (!flag(c.remove) || c.x < 0 || c.x > 127 || c.ys < -2 * 15 || c.ys > 127 || c.view_level < 0 ||
        c.view_level > 15 || free) {
        return refuse(Reason::invalid_argument);  // the map editor has its own demolish
    }
    if (!t.net->rules.modern_construction) {
        return refuse(Reason::rules_classic);  // Classic keeps the original's rules
    }
    note_tool_click(t);
    const std::optional<city::GoodsPile> pile = city::find_goods(*t.net, c.x, c.ys, c.view_level);
    if (!pile) {
        Result out = refuse(Reason::building_refused, 0x14, 0x28);  // nothing to remove there, as the tool's refusal
        out.code = -7;
        return out;
    }
    Result out;
    out.index = pile->level;
    if (c.remove != 0) {
        city::goods_delete(*t.net, *pile);
        OA4_LOG_INFO("cmd", "goods pile of {} unit(s) at ({}, {}) L{} deleted", pile->units, pile->x, pile->y,
                     pile->level);
        return out;
    }
    const std::optional<tr::Cell> to = city::goods_target(*t.net, t.city, *pile);
    if (!to) {
        OA4_LOG_INFO("cmd", "goods pile at ({}, {}) L{}: no free cell within {} rings", pile->x, pile->y, pile->level,
                     city::kGoodsMoveRadius);
        return refuse(Reason::no_goods_room);
    }
    if (!city::goods_move(*t.net, *pile, *to)) {
        return refuse(Reason::invalid_argument);
    }
    OA4_LOG_INFO("cmd", "goods pile of {} unit(s) moved ({}, {}) -> ({}, {}) L{}", pile->units, pile->x, pile->y, to->x,
                 to->y, pile->level);
    return out;
}

Result run(const BuildingDemolish& c, const Target& t, bool free) {
    if (c.x < 0 || c.x > 127 || c.ys < -2 * 15 || c.ys > 127 || c.view_level < 0 || c.view_level > 15) {
        return refuse(Reason::invalid_argument);
    }
    note_tool_click(t);
    if (!free && city::unreserve_at(*t.city, c.x, c.ys)) {
        return {};  // the demolish tool takes a reservation away for nothing (3.8.5i)
    }
    const city::DemolishResult r = city::building_demolish(*t.city, *t.state, c.x, c.ys, c.view_level, free);
    if (r.target == city::DemolishTarget::own) {
        Result out = from_building(r.remove, *t.city, *t.state, free);
        if (r.remove.refused_cash) {
            out.amount = r.total;  // the price box shows what the removal would cost
        }
        return out;
    }
    if (r.refused_cash) {
        Result out = refuse(Reason::cannot_afford, 0, kMsgCash);
        out.amount = r.total;
        return out;
    }
    if (!r.ok()) {
        Result out = refuse(Reason::building_refused, r.message.a, r.message.b);
        out.code = r.code;
        return out;
    }
    Result out;
    out.amount = r.booked;
    return out;
}

// Remake, Modern only (#133, transport.md 4.5a): build or remove a player portal.
Result run(const PortalBuild& c, const Target& t, bool free) {
    if (!flag(c.remove) || c.x < 0 || c.x > 127 || c.y < 0 || c.y > 127 || c.level < 0 || c.level > 11) {
        return refuse(Reason::invalid_argument);
    }
    if (!tr::player_portals_on(t.net->rules)) {
        return refuse(Reason::unavailable);  // the switch is off or the run is Classic
    }
    const tr::PortalResult r = tr::portal_build(*t.net, *t.state, c.x, c.y, c.level, c.remove != 0, free);
    if (r.refused_cash) {
        Result out = refuse(Reason::cannot_afford, 0, kMsgCash);
        out.amount = r.price;  // the price the question shows
        return out;
    }
    if (r.catalogue_full) {
        return refuse(Reason::catalogue_full, r.refusal.a, r.refusal.b);
    }
    if (r.check != tr::PortalCheck::ok) {
        Result out = refuse(r.check == tr::PortalCheck::vehicle ? Reason::cell_occupied : Reason::wrong_piece,
                            r.refusal.a, r.refusal.b);
        out.code = static_cast<std::int32_t>(r.check);
        return out;
    }
    Result out;
    out.amount = r.booked;
    out.index = c.level;
    return out;
}

Result run(const FreightStop& c, const Target& t, bool /*free*/) {
    if (!train_slot(c.slot) || c.stop < 0 || static_cast<std::size_t>(c.stop) >= tr::kStationCount || !flag(c.load) ||
        !flag(c.unload)) {
        return refuse(Reason::invalid_argument);
    }
    if (!tr::freight_stops_on(t.net->rules)) {
        return refuse(Reason::unavailable);  // the switch is off (always in Classic)
    }
    const tr::Vehicle& v = t.net->vehicles[static_cast<std::size_t>(c.slot)];
    if (v.model == 0) {
        return refuse(Reason::slot_empty);
    }
    if (!tr::is_freight_model(v.model) || !t.net->stations.active(static_cast<std::size_t>(c.stop))) {
        return refuse(Reason::invalid_argument);  // passenger trains carry no material; no station there
    }
    const auto blocked = static_cast<std::uint8_t>((c.load != 0 ? 0 : tr::FreightStops::kNoLoad) |
                                                   (c.unload != 0 ? 0 : tr::FreightStops::kNoUnload));
    std::uint8_t& cell = t.net->freight.blocked[static_cast<std::size_t>(c.slot)][static_cast<std::size_t>(c.stop)];
    if (cell == blocked) {
        return refuse(Reason::no_effect);
    }
    OA4_LOG_DEBUG("cmd", "freight_stop: train slot {} at station {}: load {} unload {} (was {})", c.slot, c.stop,
                  c.load, c.unload, cell);
    cell = blocked;
    Result out;
    out.index = c.slot;
    return out;
}

Result run_land(bool sell, std::int32_t x0, std::int32_t ys0, std::int32_t x1, std::int32_t ys1, std::int32_t view,
                const Target& t, bool free) {
    const auto cell = [](std::int32_t x, std::int32_t ys) { return x >= 0 && x <= 127 && ys >= -2 * 15 && ys <= 127; };
    if (!cell(x0, ys0) || !cell(x1, ys1) || view < 0 || view > 15) {
        return refuse(Reason::invalid_argument);
    }
    note_tool_click(t);
    const city::LandResult r = city::land_tool(
        *t.city, *t.state, {.sell = sell, .x0 = x0, .ys0 = ys0, .x1 = x1, .ys1 = ys1, .view_level = view}, free, true);
    if (!r.message.none()) {
        return refuse(Reason::no_ground, r.message.a, r.message.b);
    }
    if (r.refused_cash) {
        return refuse(Reason::cannot_afford, 0, kMsgCash);
    }
    Result out;
    out.amount = r.booked;
    out.code = r.cells;
    return out;
}

Result run(const LandBuy& c, const Target& t, bool free) {
    return run_land(false, c.x0, c.ys0, c.x1, c.ys1, c.view_level, t, free);
}
Result run(const LandSell& c, const Target& t, bool free) {
    return run_land(true, c.x0, c.ys0, c.x1, c.ys1, c.view_level, t, free);
}

Result from_trade(city::TradeResult r) {
    switch (r) {
        case city::TradeResult::ok:
            return {};
        case city::TradeResult::closed:
            return refuse(Reason::market_closed);
        case city::TradeResult::invalid:
            return refuse(Reason::invalid_argument);
        case city::TradeResult::over_volume:
            return refuse(Reason::over_volume);
        case city::TradeResult::no_cash:
            return refuse(Reason::no_cash);
        case city::TradeResult::over_held:
            return refuse(Reason::over_held);
    }
    return refuse(Reason::invalid_argument);
}

template <bool kBuy, class C>
Result trade(const C& c, const Target& t, bool free) {
    if (c.company < 0 || c.company >= static_cast<std::int32_t>(kCompanyCount) || c.quantity < 1 ||
        c.quantity > 0xFFFF) {
        return refuse(Reason::invalid_argument);
    }
    city::City& cty = *t.city;
    const std::uint64_t news_before = cty.state.counters.news;
    const std::int64_t cash_before = t.state->cash;
    const city::TradeResult r = with_money(*t.state, free, [&] {
        const auto company = static_cast<unsigned>(c.company);
        const auto q = static_cast<std::uint16_t>(c.quantity);
        return kBuy ? city::buy_shares(cty, *t.state, company, q) : city::sell_shares(cty, *t.state, company, q);
    });
    Result out = from_trade(r);
    out.index = c.company;
    if (out.ok()) {
        out.amount = wrap32(cash_before - t.state->cash);
        out.news = cty.state.counters.news != news_before;
    }
    return out;
}

Result run(const SharesBuy& c, const Target& t, bool free) {
    return trade<true>(c, t, free);
}
Result run(const SharesSell& c, const Target& t, bool free) {
    return trade<false>(c, t, free);
}

Result run(const SetSpeed& c, const Target& t, bool /*free*/) {
    if (c.speed < 0 || c.speed > 80) {
        return refuse(Reason::invalid_argument);
    }
    t.controls->speed = c.speed;
    return {};
}
Result run(const SetPause& c, const Target& t, bool /*free*/) {
    if (!flag(c.paused)) {
        return refuse(Reason::invalid_argument);
    }
    t.controls->paused = c.paused != 0;
    return {};
}
Result run(const SetFastForward& c, const Target& t, bool /*free*/) {
    if (!flag(c.on)) {
        return refuse(Reason::invalid_argument);
    }
    t.state->fast_forward = c.on != 0;
    return {};
}
Result run(const SetViewLevel& c, const Target& t, bool /*free*/) {
    if (c.level < 0 || c.level > 15) {
        return refuse(Reason::invalid_argument);
    }
    t.city->view_level = c.level;
    return {};
}

// Window openings (ui.md 8.4): pure simulation effects, no refusal.
Result run(const ReportOpen& /*c*/, const Target& t, bool /*free*/) {
    economy::balance_sheet_update(*t.state, *t.rules);
    return {};
}
Result run(const SubsidiaryMarketOpen& /*c*/, const Target& t, bool /*free*/) {
    Result out;
    out.code = static_cast<std::int32_t>(city::subsidiary_market_list(*t.city, *t.state));
    return out;
}
Result run(const GrowthOpen& /*c*/, const Target& t, bool /*free*/) {
    city::rebuild_on_load(*t.city, *t.state);
    t.state->population_history[0] = t.city->state.stats.population;
    return {};
}
// Name edits of the Wachstum window: characters 0x20..0x7A of the game's font, 1..16 of them.
Result run(const SetName& c, const Target& t, bool /*free*/) {
    if ((c.company != 0 && c.company != 1) || c.length < 1 || c.length > SetName::kMaxLength) {
        return refuse(Reason::invalid_argument);
    }
    const std::string text = name_text(c);
    for (const char ch : text) {
        if (static_cast<unsigned char>(ch) < 0x20 || static_cast<unsigned char>(ch) > 0x7A) {
            return refuse(Reason::invalid_argument);
        }
    }
    auto& field = c.company != 0 ? t.state->company_name : t.state->city_name;
    field.fill(0);
    std::copy(text.begin(), text.end(), field.begin());
    return {};
}
// Börse (ui.md 15.1, 8.4). The exchange has the bank's day-type and office-hours checks only; the refusal is the
// message (0x20, day type) or (0x20, office-hours flag + 6), i.e. 7 from 17:00 and 8 before 9:00.
constexpr std::int32_t kStockClosedSpeaker = 0x20;
constexpr std::uint32_t kStockNewsDrop = 5'000;
constexpr unsigned kStockNews = 0x26;

Result run(const StockOpen& /*c*/, const Target& t, bool /*free*/) {
    GameState& s = *t.state;
    if (!t.rules->tweak.bank_always_open) {
        if (s.day_type != 0) {
            return refuse(Reason::market_closed, kStockClosedSpeaker, s.day_type);
        }
        if (s.office_hours != 0) {
            return refuse(Reason::market_closed, kStockClosedSpeaker, s.office_hours + 6);
        }
    }
    city::shares_value_update(s);
    Result out;
    out.code = s.shares;
    return out;
}
// 518d:0784: the 32-bit total of the holdings against the total read on opening.
constexpr std::uint16_t kTrendKeyState = 8;  // 518d:06d2

Result run(const StockClose& c, const Target& t, bool /*free*/) {
    if (c.trend_key != 0) {
        if (t.city == nullptr) {
            return refuse(Reason::unavailable);
        }
        OA4_LOG_INFO("cmd", "stock window key 0x40: market trend {} -> {}", t.city->state.market.trend, kTrendKeyState);
        t.city->state.market.trend = kTrendKeyState;
    }
    std::uint32_t held = 0;
    for (const std::uint16_t h : t.state->shares_held) {
        held += h;
    }
    Result out;
    out.code = static_cast<std::int32_t>(held);
    if (static_cast<std::int64_t>(held) + kStockNewsDrop < c.held_at_open) {
        if (t.city == nullptr) {  // the news needs the city model; without it nothing else changes
            return refuse(Reason::unavailable);
        }
        const std::uint64_t before = t.city->state.counters.news;
        (void)city::news_event(*t.city, *t.state, kStockNews);
        out.news = t.city->state.counters.news != before;
    }
    return out;
}

Reason subsidiary_reason(city::TradeOutcome o) {
    switch (o) {
        case city::TradeOutcome::ok:
            return Reason::none;
        case city::TradeOutcome::no_entry:
            return Reason::slot_empty;
        case city::TradeOutcome::no_cash:
            return Reason::no_cash;
        case city::TradeOutcome::table_full:
            return Reason::subsidiary_table_full;
        case city::TradeOutcome::category_refused:
            return Reason::category_refused;
        case city::TradeOutcome::none_owned:
            return Reason::none_owned;
        case city::TradeOutcome::sales_limit:
            return Reason::sales_limit;
        case city::TradeOutcome::under_construction:
            return Reason::under_construction;
    }
    return Reason::invalid_argument;
}

// Filialen KAUF<OK> / VERK<OK> (5388:167a / 5388:18ce, city-and-market.md 3.5). Free (editor) runs restore the money.
template <bool kBuy, class C>
Result subsidiary_trade(const C& c, const Target& t, bool free) {
    if (c.category < 0 || c.category >= static_cast<std::int32_t>(city::kCategories) || c.entry < 0 ||
        c.entry >= static_cast<std::int32_t>(city::kSubsidiaries)) {
        return refuse(Reason::invalid_argument);
    }
    const auto cat = static_cast<unsigned>(c.category);
    const auto entry = static_cast<unsigned>(c.entry);
    const city::SubsidiaryDeal deal = with_money(*t.state, free, [&] {
        return kBuy ? city::buy_subsidiary(*t.city, *t.state, cat, entry)
                    : city::sell_subsidiary(*t.city, *t.state, cat, entry);
    });
    const Reason reason = subsidiary_reason(deal.outcome);
    if (reason != Reason::none) {
        const city::TradeMessage m = city::trade_message(deal.outcome);
        return refuse(reason, m.a, m.b);
    }
    Result out;
    out.amount = deal.amount;
    out.index = deal.index;
    return out;
}

Result run(const SubsidiaryBuy& c, const Target& t, bool free) {
    return subsidiary_trade<true>(c, t, free);
}
Result run(const SubsidiarySell& c, const Target& t, bool free) {
    return subsidiary_trade<false>(c, t, free);
}
// Super Projects, windows 55 / 56 (super-projects.md 4). Input in a state other than 0 is ignored: no change, no
// message, Reason::no_effect.
bool project_id(std::int32_t p) noexcept {
    return p == 0 || p == 1;
}

// News of the HGV window (4.6); without the city model (economy-only runs) the news is skipped with a warning.
bool hgv_news(const Target& t, unsigned id) {
    if (t.city == nullptr) {
        OA4_LOG_WARN("cmd", "super project news {:#x} skipped: no city model attached", id);
        return false;
    }
    const std::uint64_t before = t.city->state.counters.news;
    (void)city::news_event(*t.city, *t.state, id);
    return t.city->state.counters.news != before;
}

// The remake extra sp_build_over (super-projects.md 12) needs the city model (valuation, subsidiaries) and belongs to
// the game, not to the editor's free commands. nullopt: the extra may run.
std::optional<Result> sp_build_over_refusal(std::int32_t build_over, const Target& t, bool free) {
    if (!flag(build_over) || (build_over != 0 && free)) {
        return refuse(Reason::invalid_argument);
    }
    if (build_over != 0 && t.city == nullptr) {
        return refuse(Reason::unavailable);
    }
    return std::nullopt;
}

Result run(const SuperProjectPick& c, const Target& t, bool free) {
    if (!project_id(c.project) || !flag(c.flag) || (c.x >= 0 && !tr::valid_pick_point(c.flag, c.x, c.y))) {
        return refuse(Reason::invalid_argument);
    }
    if (std::optional<Result> no = sp_build_over_refusal(c.build_over, t, free)) {
        return *no;
    }
    if (!tr::project_set_direction(*t.state, c.project, c.flag)) {
        return refuse(Reason::no_effect);
    }
    if (c.x < 0) {
        return {};
    }
    // sp_build_over: the level rule reads the line with the buildings the extra would buy cleared (on a copy).
    std::int32_t buy_out = 0;
    bool bought = false;  // buildings or land (#42): ACCEPT then takes the remake's path of project_charge (#79)
    std::optional<tr::Network> cleared;
    if (c.build_over != 0) {
        // The land of #42 does not join the copy: a bought cell keeps a sprite at its level, so it blocks or frees
        // nothing, and the start-cell test (4.3) must read the terrain class the original reads.
        const city::LineBuyOut b = city::project_line_buy_out(*t.city, *t.state, c.flag, c.x, c.y);
        if (!b.replaced.empty()) {
            cleared.emplace(*t.net);
            city::clear_bought(cleared->map, b.replaced);
        }
        buy_out = b.total;
        bought = !b.empty();
    }
    const tr::PickResult r = tr::project_pick(*t.net, *t.state, c.project, c.x, c.y, cleared ? &*cleared : nullptr);
    if (!r.accepted) {
        return refuse(Reason::position_refused, r.message.a, r.message.b);
    }
    // The amount ACCEPT would book (issue #79); a combination that ACCEPT refuses shows the plain sum.
    const bool wide = t.net->rules.fix.super_project_cost;
    const std::int32_t total =
        tr::project_total(c.project, t.state->super_projects[static_cast<std::size_t>(c.project)], wide,
                          currency_rules(t.net->rules.params.currency).id);
    Result out;
    out.amount = tr::project_charge(total, wide, bought, buy_out).value_or(wrap_add(total, buy_out));
    out.code = t.state->super_projects[static_cast<std::size_t>(c.project)].level;
    return out;
}

Result run(const SuperProjectStart& c, const Target& t, bool free) {
    if (!project_id(c.project)) {
        return refuse(Reason::invalid_argument);
    }
    if (std::optional<Result> no = sp_build_over_refusal(c.build_over, t, free)) {
        return *no;
    }
    // fix.construction.super_project_cost: the 32-bit total (positive, at most 377,280,000 units: cash and the
    // i32 bookings hold it).
    const bool wide = t.net != nullptr && t.net->rules.fix.super_project_cost;
    const tr::AcceptPlan plan = tr::project_accept_plan(
        *t.state, c.project, wide, t.net != nullptr ? currency_rules(t.net->rules.params.currency).id : Currency::dm);
    if (plan.step == tr::AcceptStep::ignored) {
        return refuse(Reason::no_effect);
    }
    if (plan.step == tr::AcceptStep::duplicate) {
        return refuse(Reason::position_refused, tr::kProjectUnsuitable.a, tr::kProjectUnsuitable.b);
    }
    SuperProject& r = t.state->super_projects[static_cast<std::size_t>(c.project)];
    // sp_build_over (super-projects.md 12): the line's buildings the extra may replace, bought and removed now, and its
    // empty cells bought as own land (#42) (the right of way is bought at ACCEPT); their price joins the total, the
    // five lines keep their own rule.
    city::LineBuyOut buy;
    if (c.build_over != 0 && r.level > 0) {
        buy = city::project_line_buy_out(*t.city, *t.state, r.flag, r.px, r.py);
    }
    // Issue #79: only the original's own path may book a negative total (quirk 2); every remake path never credits.
    // Bought land (#42) counts as bought like the buildings; the parts booked below add up to buy.total.
    const std::optional<std::int32_t> charge = tr::project_charge(plan.total, wide, !buy.empty(), buy.total);
    if (!charge) {
        OA4_LOG_WARN("cmd",
                     "super project {} ACCEPT refused: total {} (cost fix {}) with buy-out {} of {} building(s) and {} "
                     "land cell(s) would credit the cash",
                     c.project, plan.total, wide, buy.total, buy.replaced.size(), buy.land.cells.size());
        return refuse(Reason::position_refused, tr::kProjectUnsuitable.a, tr::kProjectUnsuitable.b);
    }
    const std::int32_t total = *charge;
    if (!free && !tr::can_afford(*t.state, total)) {
        return refuse(Reason::cannot_afford, 0, kMsgCash);
    }
    if (r.level <= 0) {
        return refuse(Reason::position_refused, tr::kProjectUnsuitable.a, tr::kProjectUnsuitable.b);
    }
    if (!free) {
        economy::book_expense(*t.state, Category::trains, plan.total);  // vanilla: a negative total credits (quirk 2)
    }
    if (!buy.empty()) {
        if (!buy.replaced.empty()) {
            city::book_bought(*t.state, buy.replaced);
        }
        city::book_land(*t.state, buy.land.price);
        city::apply_buy_out(t.city->net->map, buy);
        t.city->state.sp_build_over_used = true;
        OA4_LOG_INFO("cmd",
                     "super project {} ACCEPT with build over: {} building(s) bought, purchase {}, removal {}; {} land "
                     "cell(s), {}",
                     c.project, buy.replaced.size(), buy.purchase, buy.removal, buy.land.cells.size(), buy.land.price);
    }
    r.state = 1;
    Result out;
    out.amount = total;
    out.index = c.project;
    if (c.project == tr::kProjectHgv) {
        out.news = hgv_news(t, tr::kNewsHgvBegins);  // the redraw in state 1
    }
    return out;
}

Result run(const SuperProjectOpen& c, const Target& t, bool /*free*/) {
    if (!project_id(c.project)) {
        return refuse(Reason::invalid_argument);
    }
    const SuperProject& r = t.state->super_projects[static_cast<std::size_t>(c.project)];
    Result out;
    out.code = r.state;
    if (c.project == tr::kProjectHgv && (r.state == 1 || r.state == 2)) {
        out.news = hgv_news(t, r.state == 1 ? tr::kNewsHgvBegins : tr::kNewsHgvDone);
    }
    return out;
}

// set_rule (issue #148): the option's value now and the options after the change.
const OptionInfo* rule_info(const SetRule& c) noexcept {
    return find_option_key(c.option);
}

bool rule_value_ok(const OptionInfo& info, std::int32_t v) noexcept {
    return info.is_switch() ? flag(v) : v >= info.min && v <= info.max;
}

std::int32_t rule_value(const RuleOptions& r, const OptionInfo& info) {
    return info.is_switch() ? (option_flag(r, info) ? 1 : 0) : option_number(r, info);
}

void set_rule_value(RuleOptions& r, const OptionInfo& info, std::int32_t v) {
    if (info.is_switch()) {
        info.flag(r) = v != 0;
    } else {
        info.number(r) = v;
    }
}

Result run(const SetRule& c, const Target& t, bool /*free*/) {
    if (!t.rules->modern_construction) {
        return refuse(Reason::rules_classic);
    }
    const OptionInfo* info = rule_info(c);
    if (info == nullptr) {
        return refuse(Reason::unknown_option);
    }
    if (!rule_value_ok(*info, c.value)) {
        return refuse(Reason::option_value);
    }
    const std::int32_t before = rule_value(*t.rules, *info);
    if (before == c.value) {
        return refuse(Reason::no_effect);
    }
    if (const RuleLock lock = rule_lock(c, t); lock != RuleLock::none) {
        Result out = refuse(Reason::rule_locked);
        out.code = static_cast<std::int32_t>(lock);
        return out;
    }
    RuleOptions& r = *t.edit_rules;
    set_rule_value(r, *info, c.value);
    if (t.net != nullptr) {
        t.net->rules.fix = r.fix;  // the transport and city rules read the options there
        t.net->rules.tweak = r.tweak;
        t.net->map.unlimited_catalogue = r.tweak.unlimited_catalogue;
    }
    economy::apply_rule_limits(*t.state, r);  // the cash cap and the saturating adds follow at once
    OA4_LOG_INFO("cmd", "rule option {} = {} (was {}) at {}-{}-{} {}:{:03}", info->id, c.value, before, t.state->year,
                 t.state->month, t.state->day, t.state->hour, t.state->sub_tick);
    return {};
}

// What each command needs besides the GameState.
template <class T>
constexpr bool kNeedsNet =
    std::is_same_v<T, VehicleBuy> || std::is_same_v<T, VehicleSell> || std::is_same_v<T, VehiclePlace> ||
    std::is_same_v<T, VehicleRemove> || std::is_same_v<T, VehicleReverse> || std::is_same_v<T, ScheduleSet> ||
    std::is_same_v<T, ScheduleMonths> || std::is_same_v<T, TrackDrag> || std::is_same_v<T, StationTool> ||
    std::is_same_v<T, StationStage> || std::is_same_v<T, TrackSlope> || std::is_same_v<T, ScheduleStop> ||
    std::is_same_v<T, VehicleRename> || std::is_same_v<T, StationRename> || std::is_same_v<T, SuperProjectPick> ||
    std::is_same_v<T, PortalBuild> || std::is_same_v<T, FreightStop> || std::is_same_v<T, DemolishGoods>;
template <class T>
constexpr bool kNeedsCity =
    std::is_same_v<T, SharesBuy> || std::is_same_v<T, SharesSell> || std::is_same_v<T, SetViewLevel> ||
    std::is_same_v<T, BuildingPlace> || std::is_same_v<T, BuildingRemove> || std::is_same_v<T, Demolish> ||
    std::is_same_v<T, BuildingReplace> || std::is_same_v<T, BuildingDemolish> || std::is_same_v<T, BuildingReserve> ||
    std::is_same_v<T, LandBuy> || std::is_same_v<T, LandSell> || std::is_same_v<T, SubsidiaryMarketOpen> ||
    std::is_same_v<T, GrowthOpen> || std::is_same_v<T, SubsidiaryBuy> || std::is_same_v<T, SubsidiarySell>;
template <class T>
constexpr bool kNeedsControls = std::is_same_v<T, SetSpeed> || std::is_same_v<T, SetPause>;

Result dispatch(const Command& c, const Target& t, bool free) {
    return std::visit(
        [&](const auto& v) -> Result {
            using T = std::remove_cvref_t<decltype(v)>;
            if ((kNeedsNet<T> && t.net == nullptr) || (kNeedsCity<T> && t.city == nullptr) ||
                (kNeedsControls<T> && t.controls == nullptr) ||
                (std::is_same_v<T, SetRule> && t.edit_rules == nullptr)) {
                return refuse(Reason::unavailable);
            }
            return run(v, t, free);
        },
        c);
}

Result execute(const Command& c, const Target& t, bool free, bool log) {
    if (t.state == nullptr || t.rules == nullptr) {
        OA4_LOG_ERROR("cmd", "command {} without a game state or rules; refused", name(c));
        return refuse(Reason::unavailable);
    }
    if (!log) {
        return dispatch(c, t, free);
    }
    const std::string text = to_string(c);
    OA4_LOG_SCOPE("cmd::apply", "{} free={} date={}-{}-{} {}:{:03} cash={}", text, free, t.state->year, t.state->month,
                  t.state->day, t.state->hour, t.state->sub_tick, t.state->cash);
    const Result r = dispatch(c, t, free);
    OA4_LOG_DEBUG("cmd", "{} free={} -> {} message ({:#x}, {:#x}) code {} amount {} index {} news {}; cash {}", text,
                  free, reason_name(r.reason), r.message_a, r.message_b, r.code, r.amount, r.index, r.news,
                  t.state->cash);
    return r;
}

}  // namespace

std::string_view reason_name(Reason r) noexcept {
    switch (r) {
        case Reason::none:
            return "ok";
        case Reason::invalid_argument:
            return "invalid_argument";
        case Reason::unavailable:
            return "unavailable";
        case Reason::not_specified:
            return "not_specified";
        case Reason::no_early_repayment:
            return "no_early_repayment";
        case Reason::bank_closed:
            return "bank_closed";
        case Reason::rich:
            return "rich";
        case Reason::amount_zero:
            return "amount_zero";
        case Reason::no_loan_slot:
            return "no_loan_slot";
        case Reason::over_limit:
            return "over_limit";
        case Reason::cannot_afford:
            return "cannot_afford";
        case Reason::slot_occupied:
            return "slot_occupied";
        case Reason::slot_empty:
            return "slot_empty";
        case Reason::on_map:
            return "on_map";
        case Reason::slope_or_switch:
            return "slope_or_switch";
        case Reason::wrong_piece:
            return "wrong_piece";
        case Reason::cell_occupied:
            return "cell_occupied";
        case Reason::layout_failed:
            return "layout_failed";
        case Reason::no_vehicle:
            return "no_vehicle";
        case Reason::bus_in_train_tool:
            return "bus_in_train_tool";
        case Reason::train_in_bus_tool:
            return "train_in_bus_tool";
        case Reason::project_train:
            return "project_train";
        case Reason::stage_refused:
            return "stage_refused";
        case Reason::catalogue_full:
            return "catalogue_full";
        case Reason::rebuild_failed:
            return "rebuild_failed";
        case Reason::start_refused:
            return "start_refused";
        case Reason::position_refused:
            return "position_refused";
        case Reason::record_failed:
            return "record_failed";
        case Reason::market_closed:
            return "market_closed";
        case Reason::over_volume:
            return "over_volume";
        case Reason::no_cash:
            return "no_cash";
        case Reason::over_held:
            return "over_held";
        case Reason::building_refused:
            return "building_refused";
        case Reason::no_materials:
            return "no_materials";
        case Reason::subsidiary_table_full:
            return "subsidiary_table_full";
        case Reason::category_refused:
            return "category_refused";
        case Reason::none_owned:
            return "none_owned";
        case Reason::sales_limit:
            return "sales_limit";
        case Reason::under_construction:
            return "under_construction";
        case Reason::no_effect:
            return "no_effect";
        case Reason::schedule_refused:
            return "schedule_refused";
        case Reason::no_ground:
            return "no_ground";
        case Reason::rules_classic:
            return "rules_classic";
        case Reason::unknown_option:
            return "unknown_option";
        case Reason::option_value:
            return "option_value";
        case Reason::rule_locked:
            return "rule_locked";
        case Reason::no_track:
            return "no_track";
        case Reason::replay_locked:
            return "replay_locked";
        case Reason::no_goods_room:
            return "no_goods_room";
    }
    return "unknown";
}

RuleLock rule_lock(const SetRule& c, const Target& t) {
    const OptionInfo* info = rule_info(c);
    if (info == nullptr || t.rules == nullptr || t.state == nullptr) {
        return RuleLock::none;  // run() refuses these with their own reasons
    }
    RuleOptions after = *t.rules;
    if (rule_value_ok(*info, c.value)) {
        set_rule_value(after, *info, c.value);
    }
    const GameState& s = *t.state;
    switch (option_mid_game(info->id)) {
        case MidGame::allowed:
            break;
        case MidGame::new_game_only:
            return RuleLock::new_game_only;
        case MidGame::random_source:
            return RuleLock::random_source;
        case MidGame::price_base:
            return RuleLock::price_base;
        case MidGame::unless_extended:
            if (!after.tweak.unlimited_catalogue && t.net != nullptr && t.net->map.extended()) {
                return RuleLock::catalogue_extended;
            }
            break;
        case MidGame::unless_planned:
            if (std::ranges::any_of(s.super_projects,
                                    [](const SuperProject& p) { return p.state == 0 && p.level >= 0; })) {
                return RuleLock::project_planned;
            }
            break;
        case MidGame::unless_over_cap:
            break;  // the money test below covers every option
        case MidGame::unless_free_placed:
            // #195: the pieces of a freely placed building are known only from the layer the switch keeps.
            if (!after.tweak.free_building_placement && t.net != nullptr && t.net->map.has_piece_entries()) {
                return RuleLock::free_placed;
            }
            break;
        case MidGame::unless_over_limit:
            // #363: the extra ports' ship records and the extra airports' planes exist only with the switch.
            if (t.city != nullptr && ((!after.tweak.more_ports && city::ports_over_limit(*t.city, s)) ||
                                      (!after.tweak.more_airports && city::airports_over_limit(*t.city)))) {
                return RuleLock::over_limit;
            }
            break;
    }
    // No change may cut money: a lower cash cap below the cash held, or the end of 64-bit money that needs it.
    const RuleOptions& now = *t.rules;
    const bool lower_cap = after.cash_max() < now.cash_max() && s.cash > after.cash_max();
    if (lower_cap || (now.tweak.cash_64bit && !after.tweak.cash_64bit && !s.money_fits_i32())) {
        return RuleLock::money_over_cap;
    }
    return RuleLock::none;
}

std::string_view rule_lock_name(RuleLock l) noexcept {
    switch (l) {
        case RuleLock::none:
            return "none";
        case RuleLock::new_game_only:
            return "new_game_only";
        case RuleLock::random_source:
            return "random_source";
        case RuleLock::price_base:
            return "price_base";
        case RuleLock::catalogue_extended:
            return "catalogue_extended";
        case RuleLock::project_planned:
            return "project_planned";
        case RuleLock::money_over_cap:
            return "money_over_cap";
        case RuleLock::free_placed:
            return "free_placed";
        case RuleLock::over_limit:
            return "over_limit";
    }
    return "unknown";
}

Result apply(const Command& c, const Target& t, bool free) {
    return execute(c, t, free, true);
}

Result validate(const Command& c, const Target& t, bool free) {
    return preview(c, t, free, {});
}

Result preview(const Command& c, const Target& t, bool free, const std::function<void(const Target& after)>& inspect) {
    if (t.state == nullptr || t.rules == nullptr) {
        return refuse(Reason::unavailable);
    }
    const TargetCopy copy(t);
    const Result r = execute(c, copy.target(), free, false);
    if (inspect) {
        inspect(copy.target());
    }
    return r;
}

}  // namespace oa4::sim::cmd
