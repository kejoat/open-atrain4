#pragma once
// Real-time pace of the simulation by game speed ("Spieltakt", docs/spec/main-loop.md "Game speed"). The original has
// no clock: each tick spins (80 - speed) x 1000 empty loop passes, so its pace depends on the CPU. The remake uses the
// pace measured in the reference setup (DOSBox, 25,000 cycles: 44.2 ticks/s at speed 0, 87.6 at speed 40, several
// thousand at 80), fitted as a tick period of 220 + 280 x (80 - speed) microseconds: 22.6 ms (44.2/s) at 0, 11.4 ms
// (87.6/s) at 40, 0.22 ms (4,545/s) at 80. Speed never changes simulation results, only how many ticks run per second.
#include <array>
#include <cstdint>
#include <string>

namespace oa4::app {

[[nodiscard]] constexpr std::int64_t tick_period_us(int speed) noexcept {
    const int s = speed < 0 ? 0 : (speed > 80 ? 80 : speed);
    return 220 + 280 * static_cast<std::int64_t>(80 - s);
}

// Modern turbo on the hourglass (#204): the first click starts fast-forward (step 0, x1), each further click raises the
// time multiplier one step up to x5. Multipliers are in tenths so x1.5 stays an integer.
inline constexpr std::array<int, 6> kTurboTenths{10, 15, 20, 30, 40, 50};
inline constexpr int kTurboMaxStep = static_cast<int>(kTurboTenths.size()) - 1;

[[nodiscard]] constexpr int turbo_tenths(int step) noexcept {
    return kTurboTenths[static_cast<std::size_t>(step < 0 ? 0 : (step > kTurboMaxStep ? kTurboMaxStep : step))];
}
// The step after one more click on the running hourglass: the next multiplier, unchanged at x5.
[[nodiscard]] constexpr int next_turbo_step(int step) noexcept {
    return step < kTurboMaxStep ? step + 1 : kTurboMaxStep;
}
// "X1", "X1.5", "X2" ... in the game's font (upper case only: lower-case letters are its umlauts).
[[nodiscard]] inline std::string turbo_label(int step) {
    const int t = turbo_tenths(step);
    std::string s = "X" + std::to_string(t / 10);
    if (t % 10 != 0) {
        s += "." + std::to_string(t % 10);
    }
    return s;
}

// Turns elapsed real time into a number of ticks; the remainder carries over to the next frame.
class TickPacer {
public:
    // Ticks due after `elapsed_us` more microseconds at `speed` and a time multiplier of `tenths` / 10, at most
    // `max_ticks` (the rest of the time is dropped, so a slow frame does not make the game race afterwards). The
    // budget counts scaled time in tenths of a microsecond, so x1.5 keeps its fraction from frame to frame.
    [[nodiscard]] std::uint32_t advance(std::int64_t elapsed_us, int speed, std::uint32_t max_ticks,
                                        int tenths = 10) noexcept {
        const std::int64_t period = tick_period_us(speed) * 10;
        budget_ += (elapsed_us < 0 ? 0 : elapsed_us) * (tenths < 1 ? 1 : tenths);
        const std::int64_t due = budget_ / period;
        if (due > static_cast<std::int64_t>(max_ticks)) {
            budget_ = 0;
            return max_ticks;
        }
        budget_ -= due * period;
        return static_cast<std::uint32_t>(due);
    }
    void reset() noexcept { budget_ = 0; }

private:
    std::int64_t budget_ = 0;
};

// The work cap of one frame (#204): runs `tick` up to `due` times and stops early when it returns false or when
// `now_ns()` has reached `deadline_ns` after a tick. Ticks that did not fit are dropped by the caller (the pacer has
// already booked their time), so a PC that cannot keep up runs at a lower effective rate instead of freezing, and
// the next frame polls the input in time. Returns the ticks run.
template <class Now, class Tick>
[[nodiscard]] std::uint32_t run_ticks_capped(std::uint32_t due, std::int64_t deadline_ns, Now&& now_ns, Tick&& tick) {
    std::uint32_t done = 0;
    while (done < due) {
        const bool go_on = tick();
        ++done;
        if (!go_on || now_ns() >= deadline_ns) {
            break;
        }
    }
    return done;
}

}  // namespace oa4::app
