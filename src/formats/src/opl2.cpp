#include "oa4/formats/opl2.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace oa4::formats {

namespace {

constexpr int kEnvMax = 0x1FF;  // 96 dB in 0.1875 dB steps
constexpr float kEnvStepDb = 0.1875F;
constexpr float kDbPerOctave = 6.0206F;
constexpr float kOutputScale = 6500.0F;  // one full-level voice = about 20 % of full scale
constexpr float kModScale = 2048.0F;     // phase units (1024 = one cycle) of a full-level modulator: +-2 cycles

constexpr std::array<std::uint8_t, 16> kMultTable{1, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 20, 24, 24, 30, 30};
constexpr std::array<std::uint8_t, 16> kKslRom{0, 32, 40, 45, 48, 51, 53, 55, 56, 58, 59, 60, 61, 62, 63, 64};
constexpr std::array<std::uint8_t, 4> kKslShift{8, 1, 2, 0};

// Envelope increments per step: rows 0..3 for rates below 12 (0/1 patterns), 4..7 rate 12, 8..11 rate 13, 12..15 rate
// 14, 16 rate 15. A step happens every 2^(12 - rate) samples; the column follows the step counter.
constexpr std::array<std::array<std::uint8_t, 8>, 17> kEgInc{{
    {0, 1, 0, 1, 0, 1, 0, 1},
    {0, 1, 0, 1, 1, 1, 0, 1},
    {0, 1, 1, 1, 0, 1, 1, 1},
    {0, 1, 1, 1, 1, 1, 1, 1},
    {1, 1, 1, 1, 1, 1, 1, 1},
    {1, 1, 1, 2, 1, 1, 1, 2},
    {1, 2, 1, 2, 1, 2, 1, 2},
    {1, 2, 2, 2, 1, 2, 2, 2},
    {2, 2, 2, 2, 2, 2, 2, 2},
    {2, 2, 2, 4, 2, 2, 2, 4},
    {2, 4, 2, 4, 2, 4, 2, 4},
    {2, 4, 4, 4, 2, 4, 4, 4},
    {4, 4, 4, 4, 4, 4, 4, 4},
    {4, 4, 4, 8, 4, 4, 4, 8},
    {4, 8, 4, 8, 4, 8, 4, 8},
    {4, 8, 8, 8, 4, 8, 8, 8},
    {8, 8, 8, 8, 8, 8, 8, 8},
}};

const std::array<float, 1024>& sine_table() {
    static const std::array<float, 1024> table = [] {
        std::array<float, 1024> t{};
        for (std::size_t i = 0; i < t.size(); ++i) {
            t[i] = static_cast<float>(std::sin((static_cast<double>(i) + 0.5) * 2.0 * std::numbers::pi / 1024.0));
        }
        return t;
    }();
    return table;
}

float wave_value(std::uint8_t wave, std::uint32_t phase) {
    const float s = sine_table()[phase & 0x3FFU];
    switch (wave & 3U) {
        case 0:
            return s;
        case 1:
            return s > 0.0F ? s : 0.0F;
        case 2:
            return std::fabs(s);
        default:
            return (phase & 0x100U) != 0 ? 0.0F : std::fabs(s);
    }
}

// Slot of a register offset (0..0x15 inside a 0x20 block), -1 for the gaps.
int slot_of_offset(int offset) {
    if (offset < 0 || offset > 0x15 || (offset & 7) > 5) {
        return -1;
    }
    return (offset / 8) * 6 + (offset & 7);
}

}  // namespace

Opl2::Opl2() {
    reset();
}

void Opl2::reset() noexcept {
    slots_ = {};
    channels_ = {};
    for (int i = 0; i < 18; ++i) {
        const int g = i / 6;
        const int r = i % 6;
        slots_[static_cast<std::size_t>(i)].channel = g * 3 + r % 3;
        slots_[static_cast<std::size_t>(i)].carrier = r >= 3;
    }
    wave_select_ = false;
    note_select_ = false;
    bd_ = 0;
    eg_counter_ = 0;
    tremolo_pos_ = 0;
    vibrato_pos_ = 0;
    lfo_sub_ = 0;
    noise_ = 1;
}

int Opl2::key_code(const Channel& c) const noexcept {
    const int bit = note_select_ ? (c.fnum >> 8) & 1 : (c.fnum >> 9) & 1;
    return (c.block << 1) | bit;
}

void Opl2::set_key(Slot& s, bool on) noexcept {
    if (on == s.key) {
        return;
    }
    s.key = on;
    if (on) {
        s.phase = 0;
        s.stage = Stage::attack;
    } else if (s.stage != Stage::off) {
        s.stage = Stage::release;
    }
}

void Opl2::rhythm_keys(std::uint8_t bd) noexcept {
    // BD: both operators of channel 6; SD: slot 16; TOM: slot 14; TC: slot 17; HH: slot 13.
    set_key(slots_[12], (bd & 0x10U) != 0);
    set_key(slots_[15], (bd & 0x10U) != 0);
    set_key(slots_[16], (bd & 0x08U) != 0);
    set_key(slots_[14], (bd & 0x04U) != 0);
    set_key(slots_[17], (bd & 0x02U) != 0);
    set_key(slots_[13], (bd & 0x01U) != 0);
}

void Opl2::write_slot(int slot, std::uint8_t reg_base, std::uint8_t v) noexcept {
    Slot& s = slots_[static_cast<std::size_t>(slot)];
    switch (reg_base) {
        case 0x20:
            s.am = (v & 0x80U) != 0;
            s.vib = (v & 0x40U) != 0;
            s.egt = (v & 0x20U) != 0;
            s.ksr = (v & 0x10U) != 0;
            s.mult = v & 0x0FU;
            break;
        case 0x40:
            s.ksl = v >> 6U;
            s.tl = v & 0x3FU;
            break;
        case 0x60:
            s.ar = v >> 4U;
            s.dr = v & 0x0FU;
            break;
        case 0x80:
            s.sl = v >> 4U;
            s.rr = v & 0x0FU;
            break;
        case 0xE0:
            s.wave = v & 3U;
            break;
        default:
            break;
    }
}

void Opl2::write_channel(int channel, std::uint8_t reg_base, std::uint8_t v) noexcept {
    Channel& c = channels_[static_cast<std::size_t>(channel)];
    const int g = channel / 3;
    const int i = channel % 3;
    Slot& mod = slots_[static_cast<std::size_t>(g * 6 + i)];
    Slot& car = slots_[static_cast<std::size_t>(g * 6 + i + 3)];
    switch (reg_base) {
        case 0xA0:
            c.fnum = static_cast<std::uint16_t>((c.fnum & 0x300U) | v);
            break;
        case 0xB0: {
            c.fnum = static_cast<std::uint16_t>((c.fnum & 0xFFU) | ((v & 3U) << 8U));
            c.block = (v >> 2U) & 7U;
            const bool key = (v & 0x20U) != 0;
            const bool rhythm_voice = (bd_ & 0x20U) != 0 && channel >= 6;
            if (!rhythm_voice) {  // the rhythm voices are keyed by the BD register
                set_key(mod, key);
                set_key(car, key);
            }
            c.key = key;
            break;
        }
        case 0xC0:
            c.feedback = (v >> 1U) & 7U;
            c.additive = (v & 1U) != 0;
            break;
        default:
            break;
    }
}

void Opl2::write(std::uint8_t reg, std::uint8_t value) noexcept {
    if (reg == 0x01) {
        wave_select_ = (value & 0x20U) != 0;
        return;
    }
    if (reg == 0x08) {
        note_select_ = (value & 0x40U) != 0;
        return;
    }
    if (reg == 0xBD) {
        const bool was_rhythm = (bd_ & 0x20U) != 0;
        bd_ = value;
        if ((value & 0x20U) != 0) {
            rhythm_keys(value);
        } else if (was_rhythm) {
            rhythm_keys(0);
            // the voices follow their own key bits again
            for (int ch = 6; ch < 9; ++ch) {
                const Channel& c = channels_[static_cast<std::size_t>(ch)];
                set_key(slots_[static_cast<std::size_t>((ch / 3) * 6 + ch % 3)], c.key);
                set_key(slots_[static_cast<std::size_t>((ch / 3) * 6 + ch % 3 + 3)], c.key);
            }
        }
        return;
    }
    const std::uint8_t base = reg & 0xE0U;
    if (base == 0x20 || base == 0x40 || base == 0x60 || base == 0x80 || base == 0xE0) {
        const int slot = slot_of_offset(reg & 0x1F);
        if (slot >= 0) {
            write_slot(slot, base, value);
        }
        return;
    }
    if (reg >= 0xA0 && reg <= 0xC8) {
        const int channel = reg & 0x0F;
        if (channel < 9 && (reg & 0xF0U) >= 0xA0U && (reg & 0xF0U) <= 0xC0U) {
            write_channel(channel, static_cast<std::uint8_t>(reg & 0xF0U), value);
        }
    }
}

int Opl2::rate_index(int rate4, const Slot& s) const noexcept {
    // rate4 = 4 * register value; 0 means "never changes".
    if (rate4 == 0) {
        return -1;
    }
    const int kc = key_code(channels_[static_cast<std::size_t>(s.channel)]);
    return std::min(63, rate4 + (s.ksr ? kc : kc >> 2));
}

void Opl2::step_envelope(Slot& s) noexcept {
    if (s.stage == Stage::off) {
        return;
    }
    int reg_rate = 0;
    switch (s.stage) {
        case Stage::attack:
            reg_rate = s.ar;
            break;
        case Stage::decay:
            reg_rate = s.dr;
            break;
        case Stage::sustain:
            if (s.egt) {
                return;
            }
            reg_rate = s.rr;
            break;
        default:
            reg_rate = s.rr;
            break;
    }
    const int r = rate_index(reg_rate * 4, s);
    if (r < 0) {
        return;
    }
    const int hi = r >> 2;
    const int lo = r & 3;
    if (s.stage == Stage::attack && hi >= 15) {
        s.env = 0;
        s.stage = Stage::decay;
        return;
    }
    const int shift = std::max(0, 12 - hi);
    if ((eg_counter_ & ((1U << shift) - 1U)) != 0) {
        return;
    }
    int row = lo;
    if (hi == 12) {
        row = 4 + lo;
    } else if (hi == 13) {
        row = 8 + lo;
    } else if (hi == 14) {
        row = 12 + lo;
    } else if (hi >= 15) {
        row = 16;
    }
    const int inc = kEgInc[static_cast<std::size_t>(row)][(eg_counter_ >> shift) & 7U];
    if (inc == 0) {
        return;
    }
    switch (s.stage) {
        case Stage::attack:
            s.env += ((~s.env) * inc) >> 3;
            if (s.env <= 0) {
                s.env = 0;
                s.stage = Stage::decay;
            }
            break;
        case Stage::decay: {
            const int sustain_level = s.sl == 15 ? 0x1F0 : s.sl << 4;
            s.env += inc;
            if (s.env >= sustain_level) {
                s.env = sustain_level;
                s.stage = Stage::sustain;
            }
            break;
        }
        default:  // sustain without the sustained bit, and release
            s.env += inc;
            if (s.env >= kEnvMax) {
                s.env = kEnvMax;
                s.stage = Stage::off;
            }
            break;
    }
}

float Opl2::slot_attenuation_db(const Slot& s, const Channel& c, int tremolo) const noexcept {
    int ksl = (kKslRom[c.fnum >> 6U] << 2) - ((8 - c.block) << 5);
    ksl = ksl < 0 ? 0 : ksl >> kKslShift[s.ksl];
    int units = s.env + (s.tl << 2) + ksl + (s.am ? tremolo : 0);
    units = std::min(units, kEnvMax);
    return static_cast<float>(units) * kEnvStepDb;
}

float Opl2::calc_slot(Slot& s, const Channel& c, float mod_phase, std::uint32_t phase_out, int tremolo) noexcept {
    s.prev_out = s.out;
    if (s.stage == Stage::off) {
        s.out = 0.0F;
        return 0.0F;
    }
    const auto phase = static_cast<std::uint32_t>(static_cast<std::int32_t>(phase_out) +
                                                  static_cast<std::int32_t>(std::lround(mod_phase)));
    const std::uint8_t wave = wave_select_ ? s.wave : 0;
    const float amp = std::exp2(-slot_attenuation_db(s, c, tremolo) / kDbPerOctave);
    s.out = wave_value(wave, phase) * amp;
    return s.out;
}

float Opl2::generate_sample() noexcept {
    // low-frequency oscillators and noise
    ++eg_counter_;
    ++lfo_sub_;
    if ((lfo_sub_ & 63U) == 0) {
        tremolo_pos_ = (tremolo_pos_ + 1U) % 210U;
    }
    if ((lfo_sub_ & 1023U) == 0) {
        vibrato_pos_ = (vibrato_pos_ + 1U) & 7U;
    }
    const std::uint32_t noise_bit = ((noise_ >> 14U) ^ noise_) & 1U;
    noise_ = (noise_ >> 1U) | (noise_bit << 22U);
    int tremolo = static_cast<int>(tremolo_pos_ < 105U ? tremolo_pos_ : 210U - tremolo_pos_) >> 2;
    if ((bd_ & 0x80U) == 0) {
        tremolo >>= 2;
    }
    constexpr std::array<int, 8> kVibPattern{0, 1, 2, 1, 0, -1, -2, -1};

    for (Slot& s : slots_) {
        step_envelope(s);
        const Channel& c = channels_[static_cast<std::size_t>(s.channel)];
        int fnum = c.fnum;
        if (s.vib) {
            const int range = (c.fnum >> ((bd_ & 0x40U) != 0 ? 7 : 8)) & 7;
            fnum += range * kVibPattern[vibrato_pos_] / 2;
        }
        const std::uint32_t base = (static_cast<std::uint32_t>(std::max(fnum, 0)) << c.block) >> 1U;
        s.phase = (s.phase + ((base * kMultTable[s.mult]) >> 1U)) & 0x7FFFFU;
        s.phase_out = (s.phase >> 9U) & 0x3FFU;
    }

    const bool rhythm = (bd_ & 0x20U) != 0;
    std::array<std::uint32_t, 18> phases{};
    for (std::size_t i = 0; i < 18; ++i) {
        phases[i] = slots_[i].phase_out;
    }
    if (rhythm) {
        const std::uint32_t hh = slots_[13].phase_out;
        const std::uint32_t tc = slots_[17].phase_out;
        const std::uint32_t rm_xor =
            (((hh >> 2U) ^ (hh >> 7U)) | ((hh >> 3U) ^ (tc >> 5U)) | ((tc >> 3U) ^ (tc >> 5U))) & 1U;
        const std::uint32_t noise = noise_ & 1U;
        phases[13] = (rm_xor << 9U) | ((rm_xor ^ noise) != 0 ? 0xD0U : 0x34U);
        const std::uint32_t hh8 = (hh >> 8U) & 1U;
        phases[16] = (hh8 << 9U) | ((hh8 ^ noise) << 8U);
        phases[17] = (rm_xor << 9U) | 0x80U;
    }

    float sum = 0.0F;
    for (int ch = 0; ch < 9; ++ch) {
        const Channel& c = channels_[static_cast<std::size_t>(ch)];
        const int g = ch / 3;
        const int i = ch % 3;
        const auto mi = static_cast<std::size_t>(g * 6 + i);
        const auto ci = mi + 3;
        Slot& mod = slots_[mi];
        Slot& car = slots_[ci];
        float fb = 0.0F;
        if (c.feedback != 0) {
            fb = (mod.out + mod.prev_out) * 4096.0F / static_cast<float>(1U << (9U - c.feedback));
        }
        if (rhythm && ch >= 7) {
            // two independent single-operator voices: HH + SD (channel 7), TOM + TC (channel 8)
            const float a = calc_slot(mod, c, ch == 7 || ch == 8 ? fb : 0.0F, phases[mi], tremolo);
            const float b = calc_slot(car, c, 0.0F, phases[ci], tremolo);
            sum += 2.0F * (a + b);
            continue;
        }
        const float m = calc_slot(mod, c, fb, phases[mi], tremolo);
        if (c.additive) {
            sum += m + calc_slot(car, c, 0.0F, phases[ci], tremolo);
        } else {
            sum += calc_slot(car, c, m * kModScale, phases[ci], tremolo);
        }
    }
    return sum;
}

void Opl2::generate(std::span<std::int16_t> out) noexcept {
    for (std::int16_t& o : out) {
        // soft knee above 60 % of full scale instead of hard clipping on loud chords and drums
        const float v = generate_sample() * kOutputScale / 32767.0F;
        const float a = std::fabs(v);
        const float y = a < 0.6F ? a : 0.6F + 0.4F * std::tanh((a - 0.6F) / 0.4F);
        o = static_cast<std::int16_t>(std::copysign(y, v) * 32767.0F);
    }
}

}  // namespace oa4::formats
