#include "oa4/save/av_codec.hpp"

#include <algorithm>
#include <bit>
#include <format>
#include <type_traits>
#include <utility>

#include "oa4/core/log.hpp"
#include "oa4/formats/error.hpp"
#include "oa4/sim/arith.hpp"

namespace oa4::save {

namespace {

constexpr std::array<ByteRange, 20> kUnused{{
    {0x004C, 4}, {0x0052, 2}, {0x0080, 2}, {0x008C, 2},  {0x00C0, 8}, {0x00CA, 4},     {0x0122, 4},
    {0x0128, 6}, {0x0138, 4}, {0x0144, 4}, {0x0160, 8},  {0x016C, 4}, {0x017A, 2},     {0x0186, 6},
    {0x0E76, 4}, {0x0E9A, 4}, {0x12A8, 2}, {0x12FA, 26}, {0x1320, 4}, {0x1AE0, 0x120},
}};

constexpr std::array<ByteRange, 3> kLostOnLoad{{{av::lost_a, 2}, {av::lost_b, 2}, {av::lost_c, 2}}};

// Reads or writes the variables of one AV image. One visitor function drives both directions, so the two cannot drift
// apart. When writing, a field is only stored if it differs from what the bytes already hold, which keeps unusual
// bytes (e.g. a high byte that is not the sign extension) of an unmodified image intact.
class Fields {
public:
    Fields(std::uint8_t* raw, bool decode) : raw_(raw), decode_(decode) {}

    [[nodiscard]] std::uint16_t rd16(std::size_t off) const {
        return static_cast<std::uint16_t>(raw_[off] | (raw_[off + 1] << 8U));
    }
    void wr16(std::size_t off, std::uint16_t v) {
        raw_[off] = static_cast<std::uint8_t>(v & 0xFFU);
        raw_[off + 1] = static_cast<std::uint8_t>(v >> 8U);
    }
    [[nodiscard]] std::uint32_t rd32(std::size_t off) const {
        return static_cast<std::uint32_t>(rd16(off)) | (static_cast<std::uint32_t>(rd16(off + 2)) << 16U);
    }
    void wr32(std::size_t off, std::uint32_t v) {
        wr16(off, static_cast<std::uint16_t>(v & 0xFFFFU));
        wr16(off + 2, static_cast<std::uint16_t>(v >> 16U));
    }

    // u16/i16 word, or a byte variable stored as a (sign-extended) word.
    template <class T>
        requires(std::is_integral_v<T> && !std::is_same_v<T, bool> && sizeof(T) <= 2)
    void w(std::size_t off, T& v) {
        const auto stored = static_cast<T>(rd16(off));
        if (decode_) {
            v = stored;
        } else if (stored != v) {
            wr16(off, static_cast<std::uint16_t>(v));
        }
    }
    // Word used as a flag: any non-zero value reads as true.
    void w(std::size_t off, bool& v) {
        const bool stored = rd16(off) != 0;
        if (decode_) {
            v = stored;
        } else if (stored != v) {
            wr16(off, v ? 1U : 0U);
        }
    }
    // Word that the state keeps in a wider type (sign-extended on read).
    void w_i16(std::size_t off, std::int32_t& v) {
        const auto stored = static_cast<std::int16_t>(rd16(off));
        if (decode_) {
            v = stored;
        } else if (stored != v) {
            wr16(off, static_cast<std::uint16_t>(v));
        }
    }
    // Two bytes at `off` only: the other half of a 32-bit variable stays as it was.
    void l(std::size_t off, std::int32_t& v) {
        const auto stored = static_cast<std::int32_t>(rd32(off));
        if (decode_) {
            v = stored;
        } else if (stored != v) {
            wr32(off, static_cast<std::uint32_t>(v));
        }
    }
    // i32 field the state keeps in 64 bits (cash and the values holding it, #152): read sign-extended, written clamped
    // to the i32 range (0x7FFFFFFF at most, never wrapped to a negative value). save_set.cpp keeps the full value in
    // the sidecar.
    void l(std::size_t off, std::int64_t& v) {
        const auto stored = static_cast<std::int32_t>(rd32(off));
        if (decode_) {
            v = stored;
        } else if (const std::int32_t clamped = sim::clamp_i32(v); stored != clamped) {
            wr32(off, static_cast<std::uint32_t>(clamped));
        }
    }
    void l(std::size_t off, std::uint32_t& v) {
        const std::uint32_t stored = rd32(off);
        if (decode_) {
            v = stored;
        } else if (stored != v) {
            wr32(off, v);
        }
    }
    // Single bit of a word.
    void bit(std::size_t off, unsigned n, bool& v) {
        const std::uint16_t mask = static_cast<std::uint16_t>(1U << n);
        const bool stored = (rd16(off) & mask) != 0;
        if (decode_) {
            v = stored;
        } else if (stored != v) {
            wr16(off, static_cast<std::uint16_t>(v ? (rd16(off) | mask) : (rd16(off) & ~mask)));
        }
    }

private:
    std::uint8_t* raw_;
    bool decode_;
};

// Flat index of a History cell: period p (0 day, 1 month, 2 fiscal year) x age a.
constexpr std::size_t kHistoryCells = 36;

template <class H>
void history_at(Fields& f, std::size_t off, H& h) {
    for (std::size_t k = 0; k < kHistoryCells; ++k) {
        f.l(off + 4 * k, h[k / 12][k % 12]);
    }
}

void visit(Fields& f, sim::GameState& s) {
    // Header and clock.
    f.w(0x0002, s.vehicle_slot);
    f.w(0x0006, s.year);
    f.w(0x0008, s.month);
    f.w(0x000A, s.day);
    f.w(0x000C, s.hour);
    f.w(0x000E, s.sub_tick);
    f.w(0x0010, s.weekday);
    f.w(0x0012, s.economy_phase);
    f.bit(av::flags_a, 0, s.year_overflow);
    f.w(0x0036, s.milestone_level);
    f.w(0x0038, s.milestone2_level);
    f.w(0x003C, s.season);
    f.w(0x0130, s.vehicle_value_discount);

    // Land valuation.
    f.w(0x0174, s.land_valuation_active);
    f.l(0x0176, s.land_sum);
    f.w(0x017C, s.subsidiary_category);
    f.w(0x017E, s.subsidiary_row);
    f.w(0x0180, s.subsidiary_list);
    f.w(0x0182, s.subsidiary_view);
    f.w(av::counter_15fc, s.subsidiary_sales);
    // City statistics DS:0x1678 + 2k: the population (k = 0) and the 17 years before (Wachstum graph).
    for (std::size_t k = 0; k < s.population_history.size(); ++k) {
        f.w(av::population_history + 2 * k, s.population_history[k]);
    }

    // Stock market: records of 26 bytes, price at +0, last Saturday's at +2 and the 11 Saturdays before at +4..+0x18
    // (the 13-week chart, city-and-market.md 4.1); shares held per company.
    for (std::size_t i = 0; i < sim::kCompanyCount; ++i) {
        f.w(0x0EA8 + 0x1A * i, s.share_price[i]);
        f.w(0x0EAA + 0x1A * i, s.share_price2[i]);
        for (std::size_t k = 0; k < s.share_history[i].size(); ++k) {
            f.w(0x0EAC + 0x1A * i + 2 * k, s.share_history[i][k]);
        }
        f.w(0x1250 + 2 * i, s.shares_held[i]);
    }

    // Bank.
    f.w_i16(0x129E, s.bank_rate);
    f.w(0x12A0, s.day_type);
    f.w(0x12A4, s.office_hours);
    f.w(0x12A6, s.economy_index);

    // Accounts (all i32).
    history_at(f, 0x1324, s.cash_hist);
    f.l(0x13B4, s.cash);
    f.l(0x13B8, s.min_cash);
    f.l(0x13BC, s.land);
    f.l(0x13C0, s.buildings);
    f.l(0x13C4, s.vehicles);
    f.l(0x13C8, s.subsidiaries);
    f.l(0x13CC, s.shares);
    for (std::size_t col = 0; col < 12; ++col) {
        const std::size_t base = 0x13D0 + 0x14 * col;
        f.l(base, s.aktiva[col]);
        f.l(base + 4, s.expenses_col[col]);
        f.l(base + 8, s.liabilities[col]);
        f.l(base + 12, s.capital[col]);
        f.l(base + 16, s.revenue_col[col]);
    }
    for (std::size_t k = 0; k < kHistoryCells; ++k) {
        const std::size_t base = 0x14C0 + 0x18 * k;
        for (std::size_t cat = 0; cat < 3; ++cat) {
            f.l(base + 4 * cat, s.expense[cat][k / 12][k % 12]);
            f.l(base + 12 + 4 * cat, s.income[cat][k / 12][k % 12]);
        }
    }
    f.l(0x1820, s.expense_misc);
    f.l(0x1824, s.expense_fees);
    f.l(0x1828, s.expense_loan_interest);
    f.l(0x182C, s.loans);
    f.l(0x1830, s.income_tax);
    f.l(0x1834, s.wealth_tax);
    f.l(0x1838, s.tax_due);
    f.l(0x183C, s.stammkapital);
    f.l(0x1840, s.profit);
    f.l(0x1844, s.sales_gain);
    f.l(0x1850, s.interest_income);
    f.w(0x1854, s.shares_total);  // low word of a 32-bit variable; the high word is carried
    for (std::size_t k = 0; k < sim::kLoanSlots; ++k) {
        f.l(0x1858 + 8 * k, s.loan_slots[k].amount);
        f.l(0x185C + 8 * k, s.loan_slots[k].due);
        f.w(0x12AA + 2 * k, s.loan_slots[k].rate);
    }
    f.l(0x18D8, s.ytd_profit);
    // Super Projects (super-projects.md 2): seven words, cost lines 2..5 at +0x0E, cost line 1 after both records.
    for (std::size_t p = 0; p < sim::kSuperProjects; ++p) {
        sim::SuperProject& r = s.super_projects[p];
        const std::size_t base = 0x12CA + 0x16 * p;
        f.w(base, r.state);
        f.w(base + 0x02, r.flag);
        f.w(base + 0x04, r.level);
        f.w(base + 0x06, r.px);
        f.w(base + 0x08, r.py);
        f.w(base + 0x0A, r.hx);
        f.w(base + 0x0C, r.hy);
        for (std::size_t k = 1; k < r.lines.size(); ++k) {
            f.w(base + 0x0E + 2 * (k - 1), r.lines[k]);
        }
        f.w(0x12F6 + 2 * p, r.lines[0]);
    }
    // Airport planes (transport.md 4.13): 5c31:0x1AAC at 0x192C and 5c31:0x1A7C at 0x195C, 24 words each.
    for (std::size_t i = 0; i < sim::kPlaneRecords; ++i) {
        sim::PlaneRecord& r = s.planes.records[i];
        const std::size_t base = 0x192C + 0x30 * i;
        const auto pcell = [&f](std::size_t off, sim::PlaneCell& c) {
            f.w(off, c.x);
            f.w(off + 2, c.y);
            f.w(off + 4, c.level);
        };
        f.w(base, r.active);
        f.w(base + 0x02, r.dir);
        f.w(base + 0x04, r.phase);
        f.w(base + 0x06, r.counter);
        pcell(base + 0x08, r.pos);
        pcell(base + 0x0E, r.prev);
        f.w(base + 0x14, r.home_x);
        f.w(base + 0x16, r.home_y);
        f.w(base + 0x18, r.ground);
        pcell(base + 0x1A, r.entry);
        f.w(base + 0x20, r.approach);
        f.w(base + 0x22, r.liftoff_x);
        f.w(base + 0x24, r.liftoff_y);
        f.w(base + 0x26, r.descent_x);
        f.w(base + 0x28, r.descent_y);
        f.w(base + 0x2A, r.steps);
        f.w(base + 0x2C, r.spare[0]);
        f.w(base + 0x2E, r.spare[1]);
    }
    // Port ships (transport.md 4.12): 6a1a:0x6420..0x6447 at 0x198C, the five records 6a1a:0x6466 at 0x19B4.
    sim::Ships& sh = s.ships;
    const auto cell = [&f](std::size_t off, sim::ShipCell& c) {
        f.w(off, c.x);
        f.w(off + 2, c.y);
    };
    f.w(0x198C, sh.phase);
    cell(0x198E, sh.mid);
    f.w(0x1992, sh.dir);
    f.w(0x1994, sh.cargo);
    f.w(0x1996, sh.hours);
    cell(0x1998, sh.head);
    cell(0x199C, sh.tail);
    cell(0x19A0, sh.prev_mid);
    cell(0x19A4, sh.prev_head);
    cell(0x19A8, sh.prev_tail);
    f.w(0x19AC, sh.current);
    for (std::size_t k = 0; k < sh.spare.size(); ++k) {
        f.w(0x19AE + 2 * k, sh.spare[k]);
    }
    for (std::size_t i = 0; i < sim::kShipRecords; ++i) {
        sim::ShipRecord& r = sh.records[i];
        const std::size_t base = 0x19B4 + 0x14 * i;
        f.w(base, r.active);
        cell(base + 0x02, r.dock);
        f.w(base + 0x06, r.dir);
        cell(base + 0x08, r.entry);
        f.w(base + 0x0C, r.in_dir);
        cell(base + 0x0E, r.edge);
        f.w(base + 0x12, r.cargo);
    }
}

[[nodiscard]] std::int16_t check_of(std::span<const std::uint8_t> b) noexcept {
    const auto rd16 = [&](std::size_t off) { return static_cast<std::uint16_t>(b[off] | (b[off + 1] << 8U)); };
    const auto cash = static_cast<std::int32_t>(static_cast<std::uint32_t>(rd16(0x13B4)) |
                                                (static_cast<std::uint32_t>(rd16(0x13B6)) << 16U));
    const std::int32_t rem = cash % 10000;  // C remainder: keeps the sign of the dividend
    const auto hi = [&](std::size_t off) { return static_cast<std::int32_t>(static_cast<std::int8_t>(b[off + 1])); };
    const std::int32_t sum =
        rem + hi(av::flags_b) + hi(av::flags_a) + (rd16(0x0006) % 10) + rd16(0x0034) + rd16(0x000A);
    return static_cast<std::int16_t>(static_cast<std::uint16_t>(sum));
}

}  // namespace

std::span<const ByteRange> av_unused_ranges() noexcept {
    return kUnused;
}

std::span<const ByteRange> av_lost_on_load_ranges() noexcept {
    return kLostOnLoad;
}

std::uint16_t AvImage::word(std::size_t offset) const {
    if (offset + 2 > kAvSize) {
        throw formats::FormatError(std::format("AV.DAT word offset 0x{:04X} outside the file", offset));
    }
    return static_cast<std::uint16_t>(raw[offset] | (raw[offset + 1] << 8U));
}

void AvImage::set_word(std::size_t offset, std::uint16_t value) {
    if (offset + 2 > kAvSize) {
        throw formats::FormatError(std::format("AV.DAT word offset 0x{:04X} outside the file", offset));
    }
    raw[offset] = static_cast<std::uint8_t>(value & 0xFFU);
    raw[offset + 1] = static_cast<std::uint8_t>(value >> 8U);
}

std::string AvImage::name() const {
    std::string text(reinterpret_cast<const char*>(raw.data() + av::name), av::name_size);
    while (!text.empty() && (text.back() == ' ' || text.back() == '\0')) {
        text.pop_back();
    }
    return text;
}

AvImage decode_av(std::span<const std::uint8_t> bytes) {
    if (bytes.size() != kAvSize) {
        throw formats::FormatError(std::format("AV.DAT: expected {} bytes, got {}", kAvSize, bytes.size()));
    }
    AvImage image;
    std::ranges::copy(bytes, image.raw.begin());
    Fields f(image.raw.data(), true);
    visit(f, image.state);
    OA4_LOG_TRACE("save", "decode_av: scenario {} date {}-{:02}-{:02} {:02}:{:03} cash {}", image.scenario(),
                  image.state.year, image.state.month, image.state.day, image.state.hour, image.state.sub_tick,
                  image.state.cash);
    return image;
}

std::vector<std::uint8_t> encode_av(const AvImage& image, AvWriteMode mode) {
    sim::GameState state = image.state;
    // #363: a ship of a port beyond the original's five records under way is written as record 4's; the save
    // sidecar keeps the real index (count_limits).
    if (state.ships.records.size() > sim::kShipRecords &&
        std::cmp_greater_equal(state.ships.current, sim::kShipRecords)) {
        state.ships.current = static_cast<std::int16_t>(sim::kShipRecords - 1);
    }
    std::vector<std::uint8_t> out(image.raw.begin(), image.raw.end());
    Fields f(out.data(), false);
    visit(f, state);
    if (mode == AvWriteMode::canonical) {
        for (const ByteRange& r : av_unused_ranges()) {
            std::fill_n(out.begin() + static_cast<std::ptrdiff_t>(r.offset), r.size, std::uint8_t{0});
        }
        for (const std::size_t off : {av::random_a, av::random_b, av::random_c}) {
            out[off] = 0;
            out[off + 1] = 0;
        }
        const auto check = static_cast<std::uint16_t>(check_of(out));
        out[av::check_value] = static_cast<std::uint8_t>(check & 0xFFU);
        out[av::check_value + 1] = static_cast<std::uint8_t>(check >> 8U);
    }
    return out;
}

std::int16_t av_check_value(const AvImage& image) noexcept {
    try {
        return check_of(encode_av(image, AvWriteMode::preserve));
    } catch (...) {
        return 0;
    }
}

}  // namespace oa4::save
