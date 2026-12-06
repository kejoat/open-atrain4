#pragma once
// Random numbers exactly as in docs/spec/rng.md and ADR 0014 (option C).
//
// rand(): Microsoft C LCG, seed 1, one step per random_range call. random_range(lo, hi) mixes rand(), the action
// counter and a time term T. The original's T is the BIOS tick count since program start (real time). The remake
// replaces it by a deterministic term (ADR 0014 and its 2026-12-06 amendment):
// - TermSource::nominal_clock (the default of a played game, GameSession): a nominal 18.2 Hz BIOS clock derived from
//   the game ticks since the session started, so the term rises over the game like the original's (rng.md
//   "Nominal clock"); the tick count is part of the save (OPENA4.JSON).
// - TermSource::game_clock (lock-step tests, the Unicorn oracle, `sim run`): hour * 312 + sub_tick, the value the
//   original's `rng-gameclock` patch returns.
// - TermSource::real_time: the opt-in "original real-time randomness" (not reproducible).

#include <chrono>
#include <cstdint>
#include <vector>

namespace oa4::sim {

enum class TermSource : std::uint8_t {
    game_clock,     // hour * 312 + sub_tick: identical to the original patched with rng-gameclock (reference runs)
    real_time,      // 18.2 Hz tick count since construction, like the BIOS counter (not reproducible)
    nominal_clock,  // nominal BIOS ticks from the session's game ticks (the game's default, reproducible)
};

// The term source of a played game (new game and load; ADR 0014 amendment of 2026-12-06).
inline constexpr TermSource kGameTermSource = TermSource::nominal_clock;

// Nominal clock rate: 72.8 BIOS ticks (18.2 Hz x 4 real seconds) per game day of 7,488 ticks = 7 per 720 game ticks.
// 4 s per game day is the original's observed pace at its default speed (original/README.md; rng.md "Nominal clock").
inline constexpr std::uint64_t kNominalBiosTicks = 7;
inline constexpr std::uint64_t kNominalPerGameTicks = 720;

// One random_range call as recorded by Rng::set_trace (tests and diagnostics check the call order with it).
struct RngDraw {
    std::int16_t lo = 0;
    std::int16_t hi = 0;
    std::int16_t result = 0;
    bool operator==(const RngDraw&) const = default;
};

class Rng {
public:
    // The default source is the reference game clock (tests, oracle); a played game uses kGameTermSource.
    explicit Rng(std::uint32_t seed = 1, TermSource source = TermSource::game_clock) noexcept;

    // Next C rand() value, 0..32767.
    [[nodiscard]] int rand() noexcept;

    // Value in [lo, hi-1] (lo if hi <= lo). `game_term` is the game-clock term (see game_clock_term()); it is used
    // only with TermSource::game_clock. All arithmetic follows the original's signed 16-bit code, including the -32768
    // edge case.
    [[nodiscard]] std::int16_t random_range(std::int16_t lo, std::int16_t hi, std::uint16_t game_term) noexcept;

    // Game ticks since midnight: hour * 312 + sub_tick (0..7487).
    [[nodiscard]] static constexpr std::uint16_t game_clock_term(unsigned hour, unsigned sub_tick) noexcept {
        return static_cast<std::uint16_t>(hour * 312U + sub_tick);
    }

    // Nominal clock: low 16 bits of floor(session_ticks x 72.8 / 7488), like the original's BIOS term at its default
    // pace. Rises by 72 or 73 per game day; the 16-bit abs in random_range flips its regime every ~450 game days.
    [[nodiscard]] static constexpr std::uint16_t nominal_clock_term(std::uint64_t session_ticks) noexcept {
        return static_cast<std::uint16_t>((session_ticks * kNominalBiosTicks / kNominalPerGameTicks) & 0xFFFFU);
    }

    // Game ticks since the session started (new game or load continues the saved count); Simulation::tick advances it
    // once per tick, whatever the source, so a later switch of the source starts from a defined value.
    void advance_session_tick() noexcept { ++session_ticks_; }
    [[nodiscard]] std::uint64_t session_ticks() const noexcept { return session_ticks_; }
    void set_session_ticks(std::uint64_t ticks) noexcept { session_ticks_ = ticks; }
    // The term random_range would use now with `game_term` as the game-clock value.
    [[nodiscard]] std::uint16_t term(std::uint16_t game_term) const noexcept;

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
    std::uint64_t session_ticks_ = 0;
    TermSource source_;
    std::chrono::steady_clock::time_point start_;
    std::vector<RngDraw>* trace_ = nullptr;
};

}  // namespace oa4::sim
