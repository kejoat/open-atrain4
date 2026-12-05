#pragma once
// Random numbers exactly as in docs/spec/rng.md and ADR 0014 (option C).
//
// rand(): Microsoft C LCG, seed 1, one step per random_range call. random_range(lo, hi) mixes rand(), the action
// counter and a time term T. The original's T is the BIOS tick count (real time); the remake's default replaces it
// by the game clock term hour * 312 + sub_tick (the same value the original's `rng-gameclock` patch returns), so
// runs are reproducible. TermSource::real_time is the opt-in "original real-time randomness".

#include <chrono>
#include <cstdint>
#include <vector>

namespace oa4::sim {

enum class TermSource : std::uint8_t {
    game_clock,  // default: reproducible, identical to the original patched with rng-gameclock
    real_time,   // 18.2 Hz tick count since construction, like the BIOS counter (not reproducible)
};

// One random_range call as recorded by Rng::set_trace (tests and diagnostics check the call order with it).
struct RngDraw {
    std::int16_t lo = 0;
    std::int16_t hi = 0;
    std::int16_t result = 0;
    bool operator==(const RngDraw&) const = default;
};

class Rng {
public:
    explicit Rng(std::uint32_t seed = 1, TermSource source = TermSource::game_clock) noexcept;

    // Next C rand() value, 0..32767.
    [[nodiscard]] int rand() noexcept;

    // Value in [lo, hi-1] (lo if hi <= lo). `game_term` is the game-clock term (see game_clock_term()); it is ignored
    // in real-time mode. All arithmetic follows the original's signed 16-bit code, including the -32768 edge case.
    [[nodiscard]] std::int16_t random_range(std::int16_t lo, std::int16_t hi, std::uint16_t game_term) noexcept;

    // Game ticks since midnight: hour * 312 + sub_tick (0..7487).
    [[nodiscard]] static constexpr std::uint16_t game_clock_term(unsigned hour, unsigned sub_tick) noexcept {
        return static_cast<std::uint16_t>(hour * 312U + sub_tick);
    }

    // The original counts fast-forward ticks and construction actions (DS:0x762C, i16, wraps).
    void note_action() noexcept {
        action_counter_ = static_cast<std::int16_t>(static_cast<std::uint16_t>(action_counter_) + 1U);
    }

    [[nodiscard]] std::uint32_t state() const noexcept { return state_; }
    void set_state(std::uint32_t state) noexcept { state_ = state; }
    [[nodiscard]] std::int16_t action_counter() const noexcept { return action_counter_; }
    void set_action_counter(std::int16_t value) noexcept { action_counter_ = value; }
    [[nodiscard]] TermSource source() const noexcept { return source_; }
    void set_source(TermSource source) noexcept { source_ = source; }
    // Appends every later random_range call to `trace` (nullptr stops recording). Not part of the game state.
    void set_trace(std::vector<RngDraw>* trace) noexcept { trace_ = trace; }

private:
    [[nodiscard]] std::uint16_t real_time_term() const noexcept;

    std::uint32_t state_;
    std::int16_t action_counter_ = 0;
    TermSource source_;
    std::chrono::steady_clock::time_point start_;
    std::vector<RngDraw>* trace_ = nullptr;
};

}  // namespace oa4::sim
