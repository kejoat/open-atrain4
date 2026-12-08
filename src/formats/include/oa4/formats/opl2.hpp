#pragma once
// A small own YM3812 (OPL2, AdLib) emulation for the music of the English floppy edition
// (docs/spec/formats/adlib-music.md). Written from the public chip documentation, not derived from another emulator's
// source; it models what the game's driver uses (two-operator voices, the four waveforms, feedback, tremolo/vibrato,
// key scale, the rhythm section) with floating-point operators and a 9-bit envelope in 0.1875 dB steps. It is "good
// enough to sound like an AdLib", not cycle exact.
#include <array>
#include <cstdint>
#include <span>

namespace oa4::formats {

class Opl2 {
public:
    // Native output rate of the chip with the usual 3.579545 MHz clock (clock / 72).
    static constexpr std::uint32_t kSampleRate = 49716;

    Opl2();

    // A register write (reg 0x01..0xF5). Unknown registers are ignored.
    void write(std::uint8_t reg, std::uint8_t value) noexcept;
    // Mono samples at kSampleRate, full scale +-32767 (a soft knee limits loud peaks).
    void generate(std::span<std::int16_t> out) noexcept;
    // Everything silent, registers cleared.
    void reset() noexcept;

private:
    enum class Stage : std::uint8_t { off, attack, decay, sustain, release };

    struct Slot {
        // registers 0x20..0xF5
        std::uint8_t mult = 0;
        std::uint8_t ksl = 0;
        std::uint8_t tl = 0;
        bool ksr = false;
        bool egt = false;  // sustained envelope
        bool vib = false;
        bool am = false;
        std::uint8_t ar = 0;
        std::uint8_t dr = 0;
        std::uint8_t sl = 0;
        std::uint8_t rr = 0;
        std::uint8_t wave = 0;
        // state
        Stage stage = Stage::off;
        int env = 0x1FF;              // attenuation, 0 = loudest, 0x1FF = silent (0.1875 dB per step)
        std::uint32_t phase = 0;      // 19 bits
        std::uint32_t phase_out = 0;  // 10 bits, before the rhythm section's changes
        float out = 0.0F;             // last output, -1..1
        float prev_out = 0.0F;
        bool key = false;
        int channel = 0;
        bool carrier = false;
    };

    struct Channel {
        std::uint16_t fnum = 0;
        std::uint8_t block = 0;
        bool key = false;
        std::uint8_t feedback = 0;
        bool additive = false;
    };

    void write_slot(int slot, std::uint8_t reg_base, std::uint8_t value) noexcept;
    void write_channel(int channel, std::uint8_t reg_base, std::uint8_t value) noexcept;
    void set_key(Slot& s, bool on) noexcept;
    void rhythm_keys(std::uint8_t bd) noexcept;
    [[nodiscard]] int key_code(const Channel& c) const noexcept;
    [[nodiscard]] int rate_index(int rate4, const Slot& s) const noexcept;
    void step_envelope(Slot& s) noexcept;
    [[nodiscard]] float slot_attenuation_db(const Slot& s, const Channel& c, int tremolo) const noexcept;
    [[nodiscard]] float calc_slot(Slot& s, const Channel& c, float mod_phase, std::uint32_t phase_out,
                                  int tremolo) noexcept;
    [[nodiscard]] float generate_sample() noexcept;

    std::array<Slot, 18> slots_{};
    std::array<Channel, 9> channels_{};
    bool wave_select_ = false;
    bool note_select_ = false;
    std::uint8_t bd_ = 0;
    std::uint32_t eg_counter_ = 0;
    std::uint32_t tremolo_pos_ = 0;
    std::uint32_t vibrato_pos_ = 0;
    std::uint32_t lfo_sub_ = 0;
    std::uint32_t noise_ = 1;
};

}  // namespace oa4::formats
