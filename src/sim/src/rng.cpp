#include "oa4/sim/rng.hpp"

#include <cstdlib>

#include "oa4/core/log.hpp"

namespace oa4::sim {

Rng::Rng(std::uint32_t seed, TermSource source) noexcept
    : state_(seed), source_(source), start_(std::chrono::steady_clock::now()) {}

int Rng::rand() noexcept {
    state_ = state_ * 214013U + 2531011U;  // wraps mod 2^32 like the C runtime
    return static_cast<int>((state_ >> 16U) & 0x7FFFU);
}

std::uint16_t Rng::real_time_term() const noexcept {
    const auto us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start_);
    // BIOS timer: 18.2065 Hz.
    const std::int64_t ticks = us.count() * 182065 / 10'000'000'000LL;
    return static_cast<std::uint16_t>(static_cast<std::uint64_t>(ticks) & 0xFFFFU);
}

std::uint16_t Rng::term(std::uint16_t game_term) const noexcept {
    switch (source_) {
        case TermSource::game_clock:
            return game_term;
        case TermSource::nominal_clock:
            return nominal_clock_term(session_ticks_);
        case TermSource::real_time:
            break;
    }
    return real_time_term();
}

std::int16_t Rng::random_range(std::int16_t lo, std::int16_t hi, std::uint16_t game_term) noexcept {
    const int r = rand();
    const int counter_part = action_counter_ % 100;  // C remainder: sign of the dividend
    const int s = counter_part + (r % 100);
    const std::uint16_t term = this->term(game_term);
    const auto sum = static_cast<std::int16_t>(static_cast<std::uint16_t>(static_cast<std::uint32_t>(s) + term));
    // 16-bit abs: -32768 stays -32768.
    const int v = sum == INT16_MIN ? static_cast<int>(sum) : std::abs(static_cast<int>(sum));
    std::int16_t result = lo;
    if (hi > lo) {
        const auto diff = static_cast<std::int16_t>(hi - lo);  // wraps for ranges wider than 32767
        if (diff == 0 || diff == -1) {
            OA4_LOG_WARN("sim", "Rng::random_range: degenerate range lo={} hi={} (diff {}), returning lo", lo, hi,
                         diff);
        } else {
            result = static_cast<std::int16_t>(lo + (v % diff));
        }
    }
    OA4_LOG_TRACE("sim", "random_range({}, {}) r={} counter={} term={} v={} -> {}", lo, hi, r, action_counter_, term, v,
                  result);
    if (trace_ != nullptr) {
        trace_->push_back({.lo = lo, .hi = hi, .result = result});
    }
    return result;
}

}  // namespace oa4::sim
